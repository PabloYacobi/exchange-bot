# Who does what — Exchange Bot project

Five people, five parts. Each person builds **only their files**, on **their own
branch**, and makes **their own commits from their own GitHub account**. At the end we
merge the branches into `main` (section 5).

Read `README.md` sections 1–5 first (about 15 minutes). Everything below refers to it.

---

## 1. The split at a glance

| Person | Part | Files they own | Requirements |
|---|---|---|---|
| **Daniel** | Matching engine | `src/book.c`, `src/exchange/engine.c` | C1 (book), C2 (order handling), C4 (cancel-on-disconnect) |
| **Leonard** | Wire protocol, sockets, market-data publishing | `src/protocol.c`, `src/net.c`, `include/exchange/udp.h`, `src/exchange/marketdata.c`, `src/launch/main.c` | C1 (protocol, net), S1 (exchange side: subscribers, sequence numbers, QUOTE/TRADE), stretch **X3** (launcher) |
| **Manuel** | Threads and server | `src/queue.c`, `src/exchange/main.c` | C1 (queue), C2 (accept loop, client threads), C4 (clean shutdown), S1 (market-data thread) |
| **Ram** | Risk, symbols, reports | `src/exchange/risk.c`, `src/exchange/report.c`, `tests/test_e2e.c` | C5 (trades.csv), S2 (symbols), S3 (risk), S4 (end-of-day), stretch **X6** (self-trade prevention) |
| **Pablo** | The trading bot | `src/bot/main.c`, `src/bot/bot.h`, `src/bot/strategies.c` | C3 (bot), S1 (bot side: feed and gap detection), S5 (strategy), tournament |

Shared files (whoever needs them adds their own lines; expect small merge conflicts):

| File | What goes in it |
|---|---|
| `src/exchange/exchange.h` | The exchange's internal types (section 3). **Manuel creates it first**; the others add fields. |
| `CMakeLists.txt` | Each person adds their own `.c` files and tests. |
| `REPORT.md` | Each person writes their own sections (section 6). |

Stretch goals: a group of 5 needs **at least two** (README section 3). We do **X3** (Leonard) and **X6** (Ram).

---

## 2. Each person's part in detail

### Daniel — Matching engine

**`src/book.c`** (contract: `include/exchange/book.h`; do not change the header)
- The order book for one symbol: price-time priority, partial fills, IOC, cancel, best bid/ask.
- Suggested design:
  - Each side is an array of **price levels**, kept sorted so the best price is the **last** element. That makes best bid/ask O(1).
  - Each level is a **FIFO linked list** of orders.
  - A **hash map** from `OrderId` to order gives an O(1) cancel.
- Rules: a trade happens at the **resting** order's price, the oldest order at a price fills first, and IOC never rests.
- Every malloc'd order is freed when it is filled, cancelled, or in `book_destroy`.
- Done when `test_book` passes under ASan and TSan.

**`src/exchange/engine.c`** — the engine thread, the **only** thread that touches books or writes to sockets
- `engine_thread()` pops `Inbound` items from the queue and handles each kind:
  - **LOGIN**: the name must be 1–8 chars and not already connected, otherwise REJECT `REJ_INVALID` and close the connection. If it's valid, find or create the account and reply ACK. The account **keeps** its position and cash across reconnects.
  - **NEW_ORDER**:
    - Check in this order: not logged in → `REJ_NOT_LOGGED_IN`; qty 0, price 0, bad side or bad flags → `REJ_INVALID`; unknown symbol → `REJ_UNKNOWN_SYMBOL`; client id already live → `REJ_DUPLICATE_ID`; then `risk_check()` (Ram).
    - If it passes, send **ACK first**, then call `book_submit`.
    - The trade callback sends a **FILL to both traders**, updates both accounts (cash and position), calls `trades_append()` (Ram) and calls `md_publish_trade()` (Leonard).
    - IOC leftover → CANCELLED for the rest, even if nothing filled.
    - At the end, call `md_publish_quote()` (Leonard) once for that symbol.
  - **CANCEL**: find the order by client id (the symbol isn't checked), call `book_cancel`, reply CANCELLED with the open qty, then call `md_publish_quote()`. If it's not found, REJECT `REJ_NOT_FOUND`.
  - **DISCONNECT**: cancel all that trader's resting orders (send nothing to them), call `md_publish_quote()` once per symbol that lost orders, close the fd, and mark the slot `SLOT_DONE`.
  - **SUBSCRIBE**: just call `md_subscribe()` (Leonard does the rest).
- **Order-id mapping:** a `LiveOrder` array of `{xid (exchange id), cid (client id), account, symbol, side, price, open qty}`. The book only knows `xid`, the trader only knows `cid`.
- `engine_free()` frees the `LiveOrder` array and destroys the books after the engine is joined.

**Be ready to explain:** the big-O of submit, cancel and best price; who frees each order; why the ACK must go before the FILLs.

### Leonard — Wire protocol and sockets

**`src/protocol.c`** (contract: `include/exchange/protocol.h`)
- `put_u32` / `get_u32` helpers with **shifts** (big-endian). Never `memcpy` an int or send a struct.
- `msg_encode`: zero all 32 bytes, write each field at its offset (README section 5). Return -1 if the type is unknown or the symbol is longer than 8 chars (use `strnlen`).
- `msg_decode`: reject an unknown type; always NUL-terminate the symbol (an 8-char symbol has no NUL on the wire).
- Done when `test_protocol` passes.

**`src/net.c`** (contract: `include/exchange/net.h`)
- `send_all` / `recv_all`: loop until every byte has gone or arrived, and retry on `EINTR`.
  - `recv` returns 0 → return 0 if no bytes had arrived yet (clean close), or -1 if it closed in the middle of a message.
- `send_msg` / `recv_msg`: encode then `send_all`; `recv_all` then decode.
- `tcp_listen`: `socket`, `SO_REUSEADDR`, `bind`, `listen`.
- `tcp_connect`: `getaddrinfo` then `connect`. Also set `TCP_NODELAY` so small messages are not delayed.
- Done when `test_net` passes.

**`include/exchange/udp.h` + UDP functions in `src/net.c`** (ours, not the contract); Manuel, Daniel and Pablo use these:
```c
void tcp_set_nodelay(int fd);
int  udp_bind(uint16_t port);                       /* exchange: fd or -1 */
int  udp_resolve(const char *host, uint16_t port,
                 struct sockaddr_storage *addr, socklen_t *len); /* bot: fd + exchange address */
int  udp_send_msg(int fd, const Message *m, const struct sockaddr *to, socklen_t len);
int  udp_recv_msg(int fd, Message *m, struct sockaddr_storage *from, socklen_t *len);
```

**Stretch X3 — `src/launch/main.c`**
- `./launch --bots N [--port P] [--md-port P] [--duration S]`
- `fork`s N children. Each child `dup2`s a pipe onto its stdout, then `exec`s `./bot` with its own `--name botK` and different strategy parameters.
- The parent reads each pipe until EOF, takes the bot's final `RESULT` line (section 3), `waitpid`s every child, and prints a P&L table.

**`src/exchange/marketdata.c`** — market-data publishing (S1, exchange side). Moved here from Daniel's engine to balance the work. These functions run **inside the engine thread** (Daniel calls them), so they need no locks:
```c
void md_subscribe(Exchange *ex, const struct sockaddr_storage *addr, socklen_t len);
void md_publish_trade(Exchange *ex, int sym, const Trade *t);
void md_publish_quote(Exchange *ex, int sym);
```
- **Subscriber list:** a fixed array in `Exchange`. A SUBSCRIBE from an address that is already in it (same IP **and** port) is ignored. Otherwise add it, then send a **snapshot**: one QUOTE per symbol to **every** subscriber, not just the new one. Sending it only to the newcomer would leave a gap in everyone else's sequence numbers.
- **Sequence numbers:** a counter in `Exchange` that starts at 1 and goes up by 1 on **every** market-data message, across all symbols.
- `md_publish_trade`: TRADE with `id` = sequence number, `side` = aggressor, symbol, qty, price.
- `md_publish_quote`: QUOTE with best bid in `qty`/`price` and best ask in `qty2`/`price2`, read with `book_best_bid` / `book_best_ask`; 0/0 for an empty side.
- Send each message to every subscriber with `udp_send_msg` on `ex->udp_fd` (Manuel opens it). UDP errors are ignored: a lost datagram is normal.
- Test it with Ram's `test_e2e.c`: subscribe two UDP sockets and check both see sequence 1, 2, 3… with no gaps.

**Be ready to explain:** why byte order matters (`10001` arriving as `287768576`); why `recv` can return part of a message; why the snapshot goes to every subscriber; why UDP and not TCP for market data.

### Manuel — Threads and server

**`src/queue.c`** (contract: `include/exchange/queue.h`)
- A ring buffer of `capacity × item_size` bytes, one mutex, and two condition variables (`not_empty`, `not_full`).
- **Always wait in a `while`**, never an `if`.
- `queue_close` sets `closed` and **broadcasts** both conditions. `queue_pop` still returns what was queued, and returns -1 only once the queue is closed **and** empty.
- Done when `test_queue` passes under **TSan**.

**`src/exchange/main.c`** (the skeleton already does argument parsing and signals)
1. Create `src/exchange/exchange.h` (section 3) and add the new arguments: `--symbols FILE`, `--eod FILE`, `--max-order-qty N`, `--max-position N`.
2. **Accept loop:**
   - Under `clients_lock`, find a `SLOT_FREE` slot. A `SLOT_DONE` slot can be reused once its thread is `pthread_join`ed.
   - Fill the slot in, then `pthread_create(client_thread)`. If there's no free slot, `close(fd)`.
3. **`client_thread`:**
   - Loop on `recv_all` (32 bytes) then `msg_decode`, and push an `IN_MESSAGE`. If the bytes don't decode, push a message with type 0; the engine rejects it.
   - When `recv` returns 0 or -1, push `IN_DISCONNECT` and return.
   - **Never `send`, never `close`** here: both are the engine's job.
4. **Market-data thread** (S1):
   - Bind the UDP socket on `--md-port` with `udp_bind`.
   - Loop `poll` (250 ms) + `udp_recv_msg` while `md_running` is set. For each SUBSCRIBE, push `IN_SUBSCRIBE` with the sender's address.
5. **Clean shutdown on Ctrl-C (C4), in this order:**
   1. Stop accepting.
   2. Call `shutdown(fd, SHUT_RDWR)` on every active client, then join every client thread.
   3. Set `md_running = 0` and join the market-data thread.
   4. Call `queue_close` and join the engine.
   5. `eod_report()` (Ram), `engine_free()` (Daniel), close files and sockets, destroy the queue and the mutex.

   ASan must print nothing.

**Be ready to explain:** why `while` and not `if`; why only the engine writes to sockets; the shutdown order.

### Ram — Risk, symbols, reports, end-to-end test

**`src/exchange/report.c`**
- `symbols_load(ex, path)` (S2):
  - Each line is a symbol name, optionally followed by a reference price like `100.00`. `#` starts a comment.
  - Parse the price into **integer ticks** with `parse_price("100.01") → 10001`. Never use `double` for money.
  - With no `--symbols` file, default to `ACME` with no reference price.
- `trades_open` / `trades_append` (C5): append to `trades.csv` and `fflush` after **every** trade:
  ```
  trade_id,time_ms,symbol,price,qty,buyer,seller,aggressor
  ```
- `eod_report(ex)` (S4): print volume, number of trades, last price and high/low per symbol. Write `eod.csv` with **exactly** these columns, in this order:
  ```
  trader,symbol,position,cash,mark,pnl
  ```
  - `mark` = the last trade price, or the reference price if there was no trade.
  - `pnl = cash + position × mark`.
  - Use `format_money(-12345) → "-123.45"`, and `int64_t` for all cash.

**`src/exchange/risk.c`** — `RejectReason risk_check(ex, account, sym, msg)` (S3 + X6):
- `REJ_RISK_LIMIT` in either case:
  - qty > `--max-order-qty`
  - buy: `position + open_buy + qty > max_position`; sell: `-position + open_sell + qty > max_position`
- `REJ_PRICE_BAND` if `|price − ref| × 100 > ref × 10`.
  - `ref` = the last trade price, or the reference price before the first trade.
  - Exactly 10 % away is allowed, and a symbol with no `ref` has no band.
  - Use `int64_t` and no division.
- **X6 self-trade prevention:** reject the incoming order if it would cross one of the **same trader's** resting orders on the other side.
  - Buy: an own sell priced ≤ the buy price. Sell: an own buy priced ≥ the sell price.
  - Document this "cancel newest" policy in the report, and say why exchanges must prevent self-trades: wash trading, fake volume.

**`tests/test_e2e.c`** — our own test (worth 5 points: "tests that catch real bugs")
- Start `./exchange` with `fork`/`exec` on a random port and connect two fake traders through Leonard's `tcp_connect` / `send_msg` / `recv_msg`.
- Check the exact replies:
  - login ACK
  - rest an order, cross it → ACK + FILL to **both** sides
  - CANCEL → CANCELLED
  - duplicate id, order before login, too big, price band → REJECT reasons
  - cancel-on-disconnect
  - market data: sequence numbers 1, 2, 3…
- Then send `SIGINT` and check the exchange exits 0 and that `trades.csv` and `eod.csv` are right.
- Add `e2e` to `PUBLIC_TESTS` in `CMakeLists.txt`.

**Be ready to explain:** why money is never a `double`; why risk limits count resting orders; the Knight Capital story if we pick that memo.

### Pablo — The trading bot

**`src/bot/bot.h`, `src/bot/main.c`, `src/bot/strategies.c`** (the skeleton already has `bot_buy`, `bot_sell`, `bot_cancel` and the `Strategy` table)
- **Login (C3):** wait for ACK; on REJECT print the reason and exit 1.
- **One thread + `poll()`** on two sockets (simpler than threads, no locks; say why in the report):
  - TCP replies: ACK, FILL, CANCELLED, REJECT.
  - UDP market data: send SUBSCRIBE with `udp_resolve` + `udp_send_msg`, then read QUOTE and TRADE.
- **Accounting in the core, not in the strategy (C3):** on every FILL, update position and cash **before** the strategy sees it:
  - buy: `position += qty; cash -= (int64_t)qty * price`
  - sell: `position -= qty; cash += (int64_t)qty * price`

  Cast to 64 bits **before** multiplying.
- **Track live orders:** add one when sent, remove it on FILL with `qty2 == 0`, on CANCELLED, or on REJECT.
- **Gap detection (S1):** remember the next expected sequence number. A bigger one means datagrams were lost, so count and log the gap. A smaller one is a duplicate or late datagram, so ignore it.
- **Strategies, as a table of function pointers (S5).** Parameters come from the command line, never constants:
  - `--strategy mm` **market maker:** quote a bid and an ask at `mid ± --spread`, size `--size`.
    - Shift both prices against your inventory (`--skew`) so you unload it.
    - Never let position + open orders exceed `--max-pos`.
    - Cancel and replace when the mid moves.
  - `--strategy noise`: sends small random IOC orders across the spread now and then. It makes trades happen in the demo; market makers alone never trade with each other.
- **Exit:**
  - On Ctrl-C, cancel every live order and wait up to 1 s for the CANCELLEDs. When the exchange closes the connection, just stop.
  - Print `position`, `cash`, and `P&L` marked at the last trade price.
  - Also print one machine-readable line for Leonard's launcher: `RESULT <name> <position> <cash_ticks> <pnl_ticks>`.
- **Tournament (Thu 3 Dec):**
  - The bot must stay connected and never send a malformed message.
  - Its final position and cash must match the exchange's `eod.csv` exactly.

**Be ready to explain:** why `poll` and not threads; why accounting lives in the core; how the market maker manages inventory.

---

## 3. Agreements between the parts (so they join without surprises)

Everyone codes against these **now**, before the other parts exist.

**`src/exchange/exchange.h`** (Manuel creates it; Daniel, Leonard and Ram add their fields; Leonard adds the subscriber array and `md_seq`):
```c
typedef enum { IN_MESSAGE, IN_DISCONNECT, IN_SUBSCRIBE } InboundKind;

typedef struct {                       /* what goes through the queue */
    InboundKind             kind;
    int                     slot;      /* index in clients[] */
    Message                 msg;       /* IN_MESSAGE; type 0 = did not decode */
    struct sockaddr_storage addr;      /* IN_SUBSCRIBE: the subscriber */
    socklen_t               addr_len;
} Inbound;

typedef enum { SLOT_FREE, SLOT_ACTIVE, SLOT_DONE } SlotState;
/* Client: state, fd, account (-1 until LOGIN), slot, thread  — under clients_lock */
/* Account: name, slot (-1 when disconnected), per symbol {position, cash, open_buy, open_sell} */
/* Symbol:  name, OrderBook *book, ref_price, last, high, low, volume, trades */

/* engine.c (Daniel) */  void *engine_thread(void *arg);  void engine_free(Exchange *ex);
/* marketdata.c (Leonard) */ void md_subscribe(Exchange *ex, const struct sockaddr_storage *addr, socklen_t len);
                         void md_publish_trade(Exchange *ex, int sym, const Trade *t);
                         void md_publish_quote(Exchange *ex, int sym);
/* risk.c   (Ram)    */  RejectReason risk_check(const Exchange *ex, int account, int sym, const Message *order);
/* report.c (Ram)    */  int symbols_load(Exchange *ex, const char *path);
                         int parse_price(const char *s, Price *out);
                         void format_money(char *buf, size_t size, int64_t ticks);
                         int trades_open(Exchange *ex);
                         void trades_append(Exchange *ex, int sym, const Trade *t);
                         void eod_report(const Exchange *ex);
```
All money (cash, P&L) is `int64_t` in ticks. Prices and quantities on the wire are `uint32_t`.

**Bot's final line** (Pablo prints it, Leonard's launcher reads it):
`RESULT <name> <position> <cash_ticks> <pnl_ticks>`

---

## 4. Order of work (deadline: tomorrow)

1. **Now, in parallel:** Daniel `book.c`, Leonard `protocol.c` + `net.c`, Manuel `queue.c` + `exchange.h`.
   - These don't depend on each other. Push each as soon as its test passes, so everyone else can build on it.
   - Ram writes `report.c` and `risk.c`, and Pablo writes the bot. Both can compile against the headers before the library works.
2. **Then:**
   - Leonard's `marketdata.c` (only needs `exchange.h` and his own UDP helpers).
   - Manuel's `main.c` and Daniel's `engine.c` (they talk to each other, so sit together).
   - Ram's `test_e2e.c` checks both.
   - Pablo tests the bot against our exchange.
3. **Last:** Leonard's launcher (X3), `REPORT.md`, rehearse the demo.

**Quick test of the whole system** (three terminals):
```bash
./build/exchange --port 9000 --md-port 9001
./build/bot --name ana --strategy mm
./build/bot --name ben --strategy noise
```

---

## 5. Git: each person commits their own part

```bash
git clone https://github.com/PabloYacobi/exchange-bot.git && cd exchange-bot
git checkout -b <your-name>/<part>          # e.g.  daniel/book
# ... work, build, test ...
git add <only your files>
git commit -m "Implement order book matching"
git push -u origin <your-name>/<part>
```
- Open a pull request into `main`. **Someone else reviews it** (Daniel ↔ Manuel, Leonard ↔ Pablo, Ram reviews whoever is free).
- **Commit often, from your own account.** The grade checks Git history, and "a member with no meaningful commits can receive 0".
- **AI rule (README section 10):** if AI wrote or changed anything in a commit, end the commit message with a line like:
  ```
  AI-assisted: Claude — first draft of recv_all; I rewrote the EOF handling
  ```
  Also add a row to the AI usage log in `REPORT.md`. Undisclosed use is academic misconduct.
- **Merge order:** library (book, protocol, net, queue) → `exchange.h` + `main.c` → `engine.c` → `risk.c` / `report.c` → bot → launcher.

**Build** (from README section 6):
```bash
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
cmake -S . -B build-tsan -G Ninja -DCP1_SANITIZE=thread && cmake --build build-tsan && ctest --test-dir build-tsan --output-on-failure
```
**Mac note:** if cmake says *"The C compiler is not able to compile a simple test program"* with `libSystem.tbd ... unknown architecture`, the conda compiler is too old for your macOS. Use Apple's: add `CC=/usr/bin/clang` in front of the first `cmake` command, and delete the `build` folder first.

---

## 6. Who writes which part of `REPORT.md`

| Section | Writer |
|---|---|
| 1. Architecture (thread diagram, locks, who frees what) | Manuel |
| 2. Design decisions (book structure + big-O; bot `poll` vs threads) | Daniel (book), Pablo (bot) |
| 3. Requirements status | Ram |
| 4. Testing + one bug story | Ram, plus each person's own bug |
| 5. Business memo (1 page, pick one topic) | Leonard |
| 6. Contributions | everyone checks their own row |
| 7. AI usage log | everyone adds their own rows |
