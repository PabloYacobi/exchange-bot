# Who does what — Exchange Bot project

Five people, five parts. Each person builds **only their files**, on **their own
branch**, and makes **their own commits from their own GitHub account**. At the end we
merge the branches into `main` (section 5).

Read `README.md` sections 1–5 first (about 15 minutes), then section 0 below: it is
what the professor announced on 2 Dec about the real exchange and tomorrow's tournament.
Every task below is written so that it works on **that** exchange, not just on ours.

---

## 0. What tomorrow really is (professor's announcement, 2 Dec)

**Deadline: final code at the START of Thursday 3 Dec's session.** That means, all done by then:
- the `final` tag pushed;
- the repository link on Blackboard;
- `fjsuarez` added as a collaborator on the repository.

The exact time is missing from the announcement; check Blackboard.

**The tournament:** one clean 20-minute session on the course exchange.

| | |
|---|---|
| Host | `cp1-exchange-ie.polandcentral.cloudapp.azure.com` |
| Orders | TCP **9000** (or **443** if a network blocks 9000) |
| Market data | UDP **9001** (or **443**) |
| Symbols | **ACME** (reference 100.00) and **IBEX** (reference 50.00) |
| Positions | start at zero every session |
| At the end | the exchange **closes every connection** |

**What is graded:**
1. Our bot stays connected for the whole session.
2. It never sends a malformed message.
3. The **position and cash it prints** at the end match its row in the exchange's
   `eod.csv`, where cash is in dollars with two decimals.

The P&L ranking is **not** graded.

**Exchange rules our bot must respect:**
- At most **200 messages per second** per connection; faster bots are slowed down.
- Send SUBSCRIBE **about every 30 s**, not in a loop.
- Bot name = our group name, at most 8 characters. Names starting `mm_` and `nz_` are the house bots.
- Between sessions, connecting fails: retry every few seconds.

**The other traders (house bots)**, the same ones in practice and in the tournament:
- **Market makers `mm_…`:**
  - `mm_…1` quotes ACME **6 cents** wide and IBEX **4 cents** wide, 100 shares.
  - `mm_…2` quotes ACME **16 cents** wide and IBEX **10 cents** wide, 300 shares.
  - Both centre on the last trade price and update every 200 ms.
  - With inventory they shift about 2 cents per 100 shares, and they stop quoting a side past 3,000 shares.
- **Noise traders `nz_…`:**
  - They send **immediate-or-cancel** orders every 0.4 s or 0.7 s, up to 60 or 120 shares.
  - They trade on a drifting opinion of the price.

**Lesson from the demo run:** orders that **rest in the book and wait** earned about 1 cent
per share. Orders that **crossed the spread** lost about 1 cent. So our bot must be a patient
market maker that quotes **inside** the house spread and never crosses it.

**Practice sessions run until tomorrow's class:** trading from :00 to :20 and from :30 to :50 every hour.
- Each session's `trades.csv`, `eod.csv` and standings appear at
  <http://cp1-exchange-ie.polandcentral.cloudapp.azure.com/> when it closes.
- **Use them:** after a session, find our row in its `eod.csv` and compare it with what our bot printed.

---

## 1. The split at a glance

| Person | Part | Files they own | Requirements |
|---|---|---|---|
| **Daniel** | Matching engine | `src/book.c`, `src/exchange/engine.c` | C1 (book), C2 (order handling), C4 (cancel-on-disconnect) |
| **Leonard** | Wire protocol, sockets, market-data publishing | `src/protocol.c`, `src/net.c`, `include/exchange/udp.h`, `src/exchange/marketdata.c`, `src/launch/main.c` | C1 (protocol, net), S1 (exchange side), stretch **X3** (launcher) |
| **Manuel** | Threads and server | `src/queue.c`, `src/exchange/main.c` | C1 (queue), C2 (accept loop, client threads), C4 (clean shutdown), S1 (market-data thread) |
| **Ram** | Risk, symbols, reports, **testing the bot for the tournament** | `src/exchange/risk.c`, `src/exchange/report.c`, `tests/test_e2e.c`, `tests/test_bot.c`, `tools/check_eod.sh` | C5 (trades.csv), S2 (symbols), S3 (risk), S4 (end-of-day), stretch **X6**, tournament checks |
| **Pablo** | The trading bot, which is **what the tournament grades** | `src/bot/main.c`, `src/bot/bot.h`, `src/bot/strategies.c` | C3 (bot), S1 (bot side), S5 (strategy), tournament |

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

**Stretch X3 — `src/launch/main.c`** (last, only if there is time)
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
  - Commit `symbols.txt` with the **same symbols as the course exchange**: `ACME 100.00` and
    `IBEX 50.00`. Our demo and tests then look like tomorrow.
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
  - Download an `eod.csv` from a practice session on the course website and check ours has
    the **same format** (same header, two decimals, a `-` for negatives).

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

**Bot testing for the tournament** (moved from Pablo and Leonard; the tournament grades exactly this)

**`tests/test_bot.c`**: unit tests of the bot's accounting, with **no network**.
- Feed messages straight into Pablo's `bot_on_message()` and `bot_on_market_data()` (section 3).
- Check position, cash and live orders after each one. Cover these cases:
  - a full fill, buy and sell
  - **partial fills**: several FILLs for one order, with `qty2` going down to 0
  - **a FILL that arrives after we sent a CANCEL**: it must still count
  - CANCELLED removes the order; REJECT `NOT_FOUND` on a cancel changes nothing
  - a big `qty × price` that only fits in 64 bits
  - market data: a sequence gap is counted; a duplicate or late datagram is ignored
  - the market maker never crosses the book: bid < best ask, ask > best bid
- Add `bot` to `PUBLIC_TESTS` in `CMakeLists.txt`. It counts for "your own tests" (5 points).
- **Write the tests first**, from section 0 and Pablo's section, so they're ready the moment Pablo's code is.

**`tools/check_eod.sh`**: checks graded item 3 after each practice session.
- Usage: `tools/check_eod.sh <eod.csv from the exchange website> <bot output file> <name>`.
- It finds our rows in `eod.csv` (`trader,symbol,position,cash,...`) and the position/cash
  lines the bot printed, then says **MATCH** or **MISMATCH** for each symbol.

**Practice sessions tonight** (:00–:20 and :30–:50): Pablo runs the bot; Ram does the rest.
1. Download that session's `eod.csv` from <http://cp1-exchange-ie.polandcentral.cloudapp.azure.com/>.
2. Run `check_eod.sh`. On a mismatch, tell Pablo which session and symbol, then add a `test_bot.c` case that reproduces it.
3. Check **port 443** works from the campus network (`--port 443 --md-port 443`), in case 9000/9001 are blocked tomorrow.
4. **Tune the parameters:** note our P&L per session for each `--spread`, `--skew`, `--qty` and `--max-pos` tried, in a small table.
   Pick the tournament settings from it. Pablo only changes code; Ram chooses numbers from the data.

**Be ready to explain:** why money is never a `double`; why risk limits count resting orders; the Knight Capital story if we pick that memo; why a fill can arrive after our cancel.

### Pablo — The trading bot (graded in tomorrow's tournament)

**`src/bot/bot.h`, `src/bot/main.c`, `src/bot/strategies.c`** (the skeleton already has `bot_buy`, `bot_sell`, `bot_cancel` and the `Strategy` table)

**Connecting (graded: "stays connected for the whole session")**
- Options: `--host`, `--port`, `--md-port`, `--name`.
  - Tournament: host `cp1-exchange-ie.polandcentral.cloudapp.azure.com`, ports 9000/9001, or 443/443 if blocked.
  - Name: our group name, at most 8 characters, never starting with `mm_` or `nz_`.
- **If the connection fails, retry every 3 s inside the bot** until the session opens. Start
  the bot a few minutes before the session.
- LOGIN, then wait for the ACK. On REJECT (name taken or invalid), print the reason and exit.
- **Never restart the bot mid-session.** The exchange keeps our position under our name, but
  a restarted bot counts from zero, and then its numbers no longer match `eod.csv`.
- **When the exchange closes the connection** (end of session): print the summary at once
  and exit. Don't try to cancel anything; the session is over.

**One thread + `poll()`** on the TCP socket, the UDP socket and a timer. No locks needed; say why in the report.
- On every wake-up, read **everything** that is waiting on both sockets, not one message.

**Market data (S1)**
- SUBSCRIBE at start, then every 5 s until the first datagram arrives, then **every 30 s**
  for the whole session.
  - The professor asks for this, and it also matters over the internet: a router forgets a
    silent UDP "connection" after ~30–60 s, and our market data would stop.
  - Never send SUBSCRIBE in a loop.
- **Gap detection:** remember the last sequence number.
  - A jump means lost datagrams: count and log the gap.
  - An older or equal number is a duplicate or late datagram: ignore it.
- Keep, **per symbol** (ACME and IBEX): best bid/ask from QUOTE and the last trade price from TRADE.

**Accounting (graded: position and cash must match `eod.csv`)**
- On **every** FILL, before the strategy sees it:
  - buy: `position += qty; cash -= (int64_t)qty * price`
  - sell: `position -= qty; cash += (int64_t)qty * price`
  - Cast to 64 bits **before** multiplying.
- This includes **partial fills** and **fills that arrive after we sent a CANCEL**. The
  announcement says these are exactly why bots disagree with `eod.csv`.
- **Track live orders:**
  - Add one when sent.
  - On a FILL, set its open qty to `qty2`; remove it when `qty2 == 0`.
  - Remove it on CANCELLED or REJECT.
  - Never cancel an order already known to be fully filled.
  - A REJECT `NOT_FOUND` on a cancel is normal: the fill crossed our cancel. It never changes position or cash.
- **Final summary**, printed on exit, one line per symbol traded, in the same units as `eod.csv`:
  `ACME position=40 cash=-4000.40 mark=100.03 pnl=1.20` (cash in **dollars, two decimals**).

**Strategy: a patient market maker (S5)**
- Wait for the first QUOTE before quoting. If a symbol has no quote yet, use its reference price.
- **Quote inside the house spread**, so our orders are the best prices and the noise traders trade with us:
  - ACME: house best is 6 cents wide, so quote about 2 cents each side of the mid (`--spread 2`).
  - IBEX: house best is 4 cents wide, so 1 cent each side (`--spread 1`).
- **Never cross the book:** bid ≤ best ask − 1 tick, ask ≥ best bid + 1 tick. Crossing pays the
  spread, which is the "crossing cost" lesson.
- **Inventory skew** (`--skew`): when long, lower both prices a little so we sell more easily; when short, raise them.
- **Position limit** (`--max-pos`, e.g. 300): never let position + our open orders on one side pass it.
- **Cancel and replace only when our price changes** (the house bots do the same). This keeps
  us far below 200 messages per second, and avoids many NOT_FOUND rejects.
- All parameters come from the command line, never constants in the code.
- Optional, if there's time: trade **both** ACME and IBEX from the same connection (one name, two books).
- Keep a simple `--strategy noise` (small random IOC orders) only for our own local demo, where
  no house bots exist. **Never use it in the tournament**: it crosses the spread.

**Make the core testable without a network** (Ram writes `tests/test_bot.c` against it, section 3):
- Message handling goes in `bot_on_message()` / `bot_on_market_data()`, not inside the `poll` loop.
- The bot sends through a function pointer, so a test can capture what it would have sent.

**Practice sessions tonight** (every :00–:20 and :30–:50):
- Run the bot for a whole session with its output saved (`| tee session.log`).
- Ram checks it against `eod.csv` and tunes the parameters. You fix whatever he finds.

**Tournament command** (Ram checks the ports and picks the final parameters):
```bash
./build/bot --host cp1-exchange-ie.polandcentral.cloudapp.azure.com --port 9000 --md-port 9001 \
  --name GROUPNAME --symbol ACME --strategy mm --spread 2 --skew 1 --qty 20 --max-pos 300 | tee tournament.log
```

**Be ready to explain:** why `poll` and not threads; why accounting lives in the core; why
resting earns the spread and crossing pays it; how the bot handles a fill that arrives after its cancel.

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

**Bot core, `src/bot/bot.h`** (Pablo writes it, Ram's `tests/test_bot.c` uses it):
```c
typedef int (*BotSendFn)(const Message *m, void *ctx); /* 0 = sent, like send_msg */
void bot_init(Bot *b, const char *name, BotSendFn send, void *ctx /* + parameters */);
void bot_on_message(Bot *b, const Message *m);     /* ACK, REJECT, FILL, CANCELLED */
void bot_on_market_data(Bot *b, const Message *m); /* QUOTE, TRADE: gaps + book state */
int64_t bot_position(const Bot *b, const char *symbol);
int64_t bot_cash(const Bot *b, const char *symbol);  /* ticks */
```

**Bot's final line** (Pablo prints it, Leonard's launcher reads it):
`RESULT <name> <position> <cash_ticks> <pnl_ticks>`

---

## 4. Order of work (deadline: start of Thursday's session)

The tournament grades only the **bot**, so the bot and the two library files it needs come first.

1. **First hour, in parallel:**
   - **Leonard: `protocol.c` + `net.c` + UDP helpers first.** The bot cannot talk to anyone without them.
   - Daniel `book.c`, Manuel `queue.c` + `exchange.h`, Ram `report.c` + `risk.c`.
   - Pablo writes the bot against the headers; Ram writes `tests/test_bot.c` against `bot.h`.
2. **As soon as Leonard's files pass their tests:** Pablo connects the bot to the **course
   exchange in a practice session**. That's the real test, and no exchange of ours is needed for it.
3. **Meanwhile:** Manuel's `main.c` + Daniel's `engine.c` (sit together), Leonard's
   `marketdata.c`, Ram's `test_e2e.c`.
4. **Every practice session tonight:** Pablo runs the bot; Ram checks its numbers with
   `tools/check_eod.sh` and tunes the parameters.
5. **Last:** `REPORT.md`, then the submission checklist (section 7), then Leonard's launcher (X3) if there is time.

**Local demo of our own exchange** (three terminals; no house bots here, so one noise bot makes trades happen):
```bash
./build/exchange --port 9000 --md-port 9001 --symbols symbols.txt
./build/bot --name ana --strategy mm --host 127.0.0.1
./build/bot --name ben --strategy noise --host 127.0.0.1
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
- **Pablo adds the other four as collaborators** (GitHub → Settings → Collaborators), or nobody else can push.
- Open a pull request into `main`. **Someone else reviews it** (Daniel ↔ Manuel, Pablo ↔ Ram, Leonard reviews whoever is free).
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

---

## 7. Submission checklist (before the START of Thursday's session)

| # | Step | Who |
|---|---|---|
| 1 | Everything merged into `main`; a fresh clone builds with **no warnings** and every test passes under ASan and TSan | Manuel checks |
| 2 | Bot's numbers matched `eod.csv` in at least one full practice session | Ram checks, Pablo fixes |
| 3 | `REPORT.md` complete, AI usage log included | Ram collects |
| 4 | `fjsuarez` added as a collaborator on the repo | Pablo |
| 5 | `git tag final && git push origin final` on the last commit | Pablo |
| 6 | Repository link posted on Blackboard | Pablo |
| 7 | Bot started a few minutes before the tournament with the command in section 2 (it retries until the session opens), output saved with `tee` | Pablo |
