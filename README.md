# Group Project — Build a Stock Exchange

| | |
|---|---|
| **Weight** | 20 % of the course grade |
| **Groups** | 3–5 students |
| **Final submission** | Wed 25 Nov 2026, 23:59 |
| **Presentations** | Thu 26 Nov and Thu 3 Dec |

Every group builds the same system: a small **electronic stock exchange** and an
**algorithmic trader** that trades on it, in C.

This is what Nasdaq, BME (Bolsa de Madrid) and every high-frequency trading
firm run at their core. They write it in C and C++ for the reasons this course
has covered: control over memory, no garbage-collector pauses, and threads
that really run in parallel.

Everyone uses the **same wire protocol**, so any group's bot can trade on any
other group's exchange. In the last session, all the bots trade against each
other on one exchange: a **trading tournament**.

---

## 1. The business in five minutes

An exchange is a meeting point. Buyers and sellers send **orders** and the
exchange **matches** them.

| Term | Meaning |
|---|---|
| **Limit order** | "Buy 100 ACME at **at most** $100.03" or "Sell 50 ACME at **at least** $100.01". |
| **Order book** | All the orders that have not been filled yet, for one stock. Buy orders (**bids**) on one side, sell orders (**asks**) on the other. |
| **Best bid / best ask** | The highest price anyone is willing to pay / the lowest anyone is willing to accept. |
| **Spread** | Best ask − best bid. This gap is how market makers earn money. |
| **Price-time priority** | A better price fills first. At the same price, the order that arrived first fills first. |
| **Fill / trade** | A buy and a sell matched for some quantity at some price. An order can fill in several pieces (**partial fills**). |
| **IOC** (immediate-or-cancel) | "Fill what you can right now; cancel the rest." It never waits in the book. |
| **Maker / taker** | The resting order *makes* liquidity; the incoming order that hits it *takes* it. |
| **Position / P&L** | How many shares you hold (negative = short) / how much money you have made or lost. |

### A worked example

The ACME book at 09:00:05:

```
          BIDS (buy)                          ASKS (sell)
    qty     price                       price      qty
    300     99.99   <- best bid         100.01     100 (Ana,  09:00:01)  <- best ask
    500     99.98                       100.01      50 (Ben,  09:00:03)
                                        100.03     200 (Cris, 09:00:04)

                    spread = 100.01 - 99.99 = 0.02
```

Dana sends **BUY 180 @ 100.03**. The exchange walks the ask side from the best price:

| # | Seller | Qty | Price | Why |
|---|---|---|---|---|
| 1 | Ana | 100 | 100.01 | best price, and first in time at that price |
| 2 | Ben | 50 | 100.01 | same price, arrived later |
| 3 | Cris | 30 | 100.03 | next level; still within Dana's limit |

Dana is completely filled. She paid **the resting prices**, not her limit: she
was willing to pay 100.03 and paid 100.01 for most of it. Cris still has 170
shares resting at 100.03. The new best ask is 100.03 and the spread is 0.04.

### Money is never a `double`

`0.1 + 0.2 == 0.3` is false in binary floating point. An exchange that
loses a fraction of a cent per trade, a million trades a day, has a very
expensive bug. Prices here are **integer ticks**: 1 tick = 1 cent, so $100.01
is `10001`. Print it as `printf("%u.%02u", p / 100, p % 100)`.

Prices and quantities on the wire are unsigned 32-bit. **Cash, positions and
P&L are not:** they go negative, and `qty * price` overflows 32 bits at about
$43 million. Keep them in **signed 64-bit** integers (`int64_t`, in ticks), and
cast to 64 bits *before* you multiply.

---

## 2. What you build

```
          orders (TCP)                                               replies (TCP)
   bots ───────────────> client threads ───┐                       ┌──> ACK / FILL / CANCELLED / REJECT
                           (1 per bot)     ├──> inbound ──> engine ┼──> trades.csv      (audit trail)
   bots ───────────────> market-data ──────┘     queue      thread └──> QUOTE / TRADE   (market data, UDP)
       SUBSCRIBE (UDP)     thread
```

| Program | What it does |
|---|---|
| `exchange` | Accepts many bots over TCP. One thread per connection reads orders and pushes them onto a queue. A small **market-data thread** reads SUBSCRIBE datagrams from the UDP socket and pushes them onto the **same** queue. **One engine thread** owns all the order books and the subscriber list, matches orders, replies to traders, writes the audit trail and publishes market data over UDP. |
| `bot` | Connects, logs in, listens to market data, and trades with a strategy. Keeps track of its own position and P&L. |

**The single-writer rule.** Only the engine thread ever touches an order book,
and only the engine thread ever **writes** to a socket — every reply,
including the ACK to a LOGIN. Client threads only read. The books therefore
need no locks at all, no socket is written by two threads, and the only
shared structure between threads is the queue (plus the table of connection
slots, which the accept loop and the engine share). Real exchanges are built this way, because
locks inside the matching path are slow and a source of bugs. Keep the rule
and most of your threading problems never happen.

### What the course gives you, and where

| You need | Session |
|---|---|
| structs, dynamic arrays, `realloc`, ownership | 6, 7, 8 |
| files (`trades.csv`, config), `argv` | 9 |
| `LOG` macro, `#ifdef` | 11 |
| byte order, shifts and masks, flag bits | 12 |
| enums, `typedef`, function pointers (strategies, callbacks) | 13 |
| threads, mutexes, condition variables | 16, 17 |
| `fork`/`exec`, pipes (stretch goal) | 18 |
| sockets, TCP and UDP | 19, 20 |
| TLS (stretch goal) | 21 |

---

## 3. Requirements

Requirements are in three tiers. **Core** is needed to pass the project.
**Standard** is what a good project has. **Stretch** is how you get the top
marks: groups of 3 do **at least one** stretch item, groups of 4–5 **at least two**.

### Core

- **C1 — The library.** Implement `src/book.c`, `src/protocol.c`, `src/net.c`
  and `src/queue.c` against the headers in `include/exchange/`. All public tests
  pass, under AddressSanitizer **and** ThreadSanitizer. The instructor runs
  more hidden tests on the same functions.
- **C2 — The exchange.** TCP server, at least **8 simultaneous traders**, one
  thread per connection plus the engine thread. Handles LOGIN, NEW_ORDER and
  CANCEL, with every reply in section 5. At least one symbol (`ACME`).
- **C3 — A bot.** Connects, logs in, places and cancels orders, and keeps its
  position and cash correct from its FILLs. On exit it prints position, cash
  and P&L. Any strategy is fine for core, even a random one.
- **C4 — Clean shutdown.** Ctrl-C on the exchange: every thread joined, every
  socket and file closed, everything freed. ASan reports nothing. When a bot
  disconnects, its resting orders are cancelled (**cancel-on-disconnect**: real
  exchanges do this to protect traders whose connection drops).
- **C5 — Audit trail.** Every trade is appended to `trades.csv`, one line per
  trade, flushed as it happens:
  ```
  trade_id,time_ms,symbol,price,qty,buyer,seller,aggressor
  1,1794470405123,ACME,100.01,100,dana,ana,B
  ```

### Standard

- **S1 — Market data over UDP.** SUBSCRIBE, then TRADEs and QUOTEs exactly as
  section 5, rule 6 says. The bot uses the feed and
  **detects gaps** in the sequence numbers. UDP can lose datagrams.
- **S2 — Several symbols.** At least 3, read at start-up from a file given with
  `--symbols FILE`. One symbol per line, optionally followed by a **reference
  price** (the previous day's close); `#` starts a comment:
  ```
  # symbol  reference price
  ACME      100.00
  IBEX      50.00
  ```
  Orders for other symbols get REJECT `REJ_UNKNOWN_SYMBOL`.
- **S3 — Pre-trade risk checks.** Configurable limits, rejected with the right
  `RejectReason`:
  - `REJ_RISK_LIMIT` if the order's quantity is above the per-order maximum, or
    if it could take the trader's position past the per-symbol maximum,
    **counting their resting orders on the same side**. For a buy:
    `position + open buy qty + qty > max_pos`; for a sell:
    `-position + open sell qty + qty > max_pos`.
  - `REJ_PRICE_BAND` if the price is more than 10 % away from the **last trade
    price**, or, before the first trade, from the reference price. A symbol
    with neither has no band yet. In integers, with no division:
    reject if `|price - ref| * 100 > ref * 10`. Exactly 10 % away is allowed.

  These are the controls regulators require after real disasters (section 8).
- **S4 — End-of-day report.** On shutdown the exchange prints, per symbol,
  volume, number of trades, last price and high/low, and writes `eod.csv`
  starting with **exactly** these six columns, in this order (the grading
  scripts read them by position and ignore any extra columns after `pnl`):
  ```
  trader,symbol,position,cash,mark,pnl
  dana,ACME,180,-18002.40,100.03,3.00
  ```
  One row per trader and symbol they traded (rows where position and cash are
  both 0 may be left out). `cash` is the sum of what they received for sales
  minus what they paid for purchases; `mark` is the last trade price (the
  reference price if there was none); `pnl = cash + position × mark`. Money is
  printed with two decimals and a leading `-` when negative.
- **S5 — A real strategy.** For example a **market maker** (quote both sides
  around the mid price, skew prices to unload inventory, respect a position
  limit) or **mean reversion**. Parameters come from the command line or a
  file, not constants in the code.

### Stretch (pick one or two)

| | Stretch goal | Sessions |
|---|---|---|
| X1 | **Latency.** Timestamp each order in and out with `clock_gettime(CLOCK_MONOTONIC)`. Report p50 / p99 / max in a histogram, under load from 8 bots. | 16–17 |
| X2 | **Fast cancel.** A hash map from order id to order for O(1) cancel. Show a benchmark against the linear version. | 7, 8 |
| X3 | **Launcher.** A `launch` program that `fork`s and `exec`s N bots with different parameters and collects each bot's final P&L through a pipe. | 18 |
| X4 | **TLS** on the order-entry connection, with OpenSSL. | 21 |
| X5 | **Lock-free queue.** A single-producer/single-consumer ring buffer with C11 `<stdatomic.h>`, replacing the mutex queue on one path. Measure the difference. | 17 |
| X6 | **Self-trade prevention.** A trader's buy must never fill against their own sell. Real exchanges cancel the incoming order, the resting one, or both: choose one, document it, and explain in the report why exchanges must prevent self-trades at all. | — |
| X7 | **Maker-taker fees.** Charge takers, pay makers a rebate, both in ticks per share, set with `--taker-fee` / `--maker-rebate` on the exchange **and** the bot. FILL has no fee field, so the bot computes its own fees. Keep `cash` in `eod.csv` fee-free and add a `fees` column after `pnl`. | — |
| X8 | **Web dashboard.** A tiny HTTP endpoint that returns the top of every book as JSON for a browser. | 23 |
| X9 | **Record and replay.** Record the market-data feed to a binary file, and replay it to a bot at the original speed or faster. | 9 |

Something else you would rather build? Ask first: it can count as a stretch goal.

---

## 4. The library contract

The headers in `include/exchange/` are the **contract**. Do not change them.
The instructor's hidden tests, and every other group's code, depend on them.
**How** you implement them is your design, and you explain it in the report.

| Header | You implement | Notes |
|---|---|---|
| `types.h` | — | `Order`, `Trade`, `Price`, `Side`, `ORDER_IOC`. |
| `book.h` | `src/book.c` | One symbol. Price-time priority, partial fills, IOC, cancel, best bid/ask. Trades are reported through a **callback** (a function pointer). Not thread-safe, and it does not need to be. |
| `protocol.h` | `src/protocol.c` | Encode/decode 32-byte messages. |
| `net.h` | `src/net.c` | `send_all`/`recv_all` turn the TCP byte stream into whole messages. `tcp_listen`/`tcp_connect` are yours to shape. |
| `queue.h` | `src/queue.c` | A bounded, blocking, thread-safe FIFO. |
| `log.h` | — | `LOG("...", ...)` from Session 11. Extend it if you like. |

Questions your design must answer (and the report must explain): How does the
book find the best price quickly? How does it keep time order inside a price
level? How does it find an order to cancel? Who owns each block of memory,
and who frees it?

---

## 5. The wire protocol

Every message, in both directions and on both TCP and UDP, is **exactly 32
bytes**. Integers are unsigned 32-bit, **big-endian** (network byte order).

| Offset | Size | Field | |
|---|---|---|---|
| 0 | 1 | `type` | one ASCII letter, see below |
| 1 | 1 | `side` | `'B'`, `'S'`, or 0 |
| 2 | 1 | `flags` | NEW_ORDER: `ORDER_IOC` bits · REJECT: the `RejectReason` |
| 3 | 1 | reserved | always 0 |
| 4 | 4 | `id` | client order id, or market-data sequence number |
| 8 | 8 | `symbol` | ASCII, padded with zero bytes; uses all 8 bytes if the symbol is 8 characters long |
| 16 | 4 | `qty` | |
| 20 | 4 | `price` | ticks |
| 24 | 4 | `qty2` | |
| 28 | 4 | `price2` | ticks |

Any field a message does not use is 0.

| Type | Direction | Meaning of the fields |
|---|---|---|
| `L` LOGIN | bot → exchange, TCP | `symbol` = trader name (1–8 chars) |
| `N` NEW_ORDER | bot → exchange, TCP | `side`, `flags`, `id` = **client order id** (chosen by the bot), `symbol`, `qty`, `price` = limit |
| `C` CANCEL | bot → exchange, TCP | `id` = client order id, `symbol` |
| `A` ACK | exchange → bot, TCP | the order was accepted: `side`, `id`, `symbol`, `qty`, `price` echoed. For a LOGIN: `id` = 0, `symbol` = name |
| `R` REJECT | exchange → bot, TCP | `id` = client order id (0 for LOGIN), `symbol`, `flags` = reason |
| `F` FILL | exchange → bot, TCP | `side` = **your** side, `id` = **your** client order id, `symbol`, `qty` = filled now, `price` = fill price, `qty2` = what is still open |
| `X` CANCELLED | exchange → bot, TCP | `id`, `symbol`, `qty` = quantity cancelled |
| `S` SUBSCRIBE | bot → exchange, **UDP** | no fields. The exchange sends market data to the address the datagram came from |
| `T` TRADE | exchange → subscribers, **UDP** | `id` = sequence number, `side` = aggressor, `symbol`, `qty`, `price` |
| `Q` QUOTE | exchange → subscribers, **UDP** | `id` = sequence number, `symbol`, `qty`/`price` = best bid, `qty2`/`price2` = best ask (0/0 if that side is empty) |

### How the exchange must behave

1. The first message on a connection must be LOGIN. A missing, empty or
   already-connected name gets REJECT `REJ_INVALID` and the connection is closed.
   A good LOGIN gets ACK. Any order before LOGIN gets REJECT `REJ_NOT_LOGGED_IN`.
   A name that disconnects may log in again later, and **keeps** its position
   and cash: an account belongs to the name, not to the connection.
2. Client order ids are chosen by the bot and must be unique among that
   trader's **live** orders, across all symbols, otherwise REJECT
   `REJ_DUPLICATE_ID`. Once an order is filled or cancelled its id may be
   reused (a counter that only goes up is simplest). The exchange assigns its
   own `OrderId` internally and maps between the two. Bots never see it.
3. A NEW_ORDER gets **either** exactly one REJECT, **or** one ACK followed by
   zero or more FILLs. The ACK always comes first. An order with `qty` 0,
   `price` 0, a `side` other than `'B'`/`'S'`, or a flag bit other than
   `ORDER_IOC` gets REJECT `REJ_INVALID`. Every trade sends a FILL to
   **both** traders. If an IOC order is not completely filled, the rest is
   reported with CANCELLED — also when **nothing** filled: ACK, then
   CANCELLED for the full quantity, never a REJECT.
4. CANCEL finds the order by `id` alone (the `symbol` field is not checked).
   It gets CANCELLED with the quantity that was still open, or REJECT
   `REJ_NOT_FOUND`.
5. When a connection closes, all that trader's resting orders are cancelled.
   Nothing is sent to the trader, who is gone.
6. Market data. Sequence numbers start at 1 and go up by 1 for every
   market-data message, over all symbols together. The exchange publishes:
   - after every **accepted** NEW_ORDER: one TRADE per trade, then one QUOTE
     for that symbol — even if the order did not change the top of the book;
   - after every successful CANCEL: one QUOTE for that symbol;
   - after cancel-on-disconnect: one QUOTE per symbol that lost orders;
   - when a new subscriber registers: one QUOTE per symbol (a snapshot).

   Every market-data message goes to **every** subscriber, snapshots
   included: sending a snapshot only to the newcomer would leave a gap in
   everyone else's sequence numbers. A SUBSCRIBE from an address (IP and
   port) that is already subscribed is ignored. Rejected messages publish
   nothing.

Do **not** `send()` a struct directly. The compiler adds padding, and your
laptop is little-endian while the wire is big-endian (Session 8,
`struct {char, double, char}` is 24 bytes). Write each field byte by byte with
shifts.

---

## 6. Getting started

### Your group repository

Each group shares **one private repository** in the course organization,
through Classroom 50, the same tool as the homeworks.

1. **By Thu 29 Oct**, one member submits the group on Blackboard: a group
   name, and every member's full name and **GitHub username**. The instructor
   then creates the group. You cannot accept the assignment before that.
2. **Every member** accepts the assignment, from the link on Blackboard or with:
   ```bash
   gh student accept ie-computer-programming computer-programming-1 project-exchange
   ```
   The first member to accept creates the repository,
   `computer-programming-1-project-exchange-group-N`. Everyone else gets push
   access to the **same** repository. `gh student team list ie-computer-programming
   computer-programming-1 project-exchange` shows your group.
3. Each member clones it and works on branches (section 10). The skeleton
   includes a GitHub Actions workflow: every push gets a green or red tick from
   the public tests, under both sanitizers, with warnings counted as errors.
4. **Milestones are tags** (section 7). Pushing `checkpoint-1`, `checkpoint-2` or
   `final` runs the instructor's feedback tests on that commit, public and
   hidden, under ASan and TSan. A score and one line per test appear a few
   minutes later in the newest entry of your repository's **Releases** tab.
   That score is feedback for C1 only. Your project grade comes from section 9,
   after the `final` tag.

Do not rename the repository, make it public, or delete its releases: all
three break grading. A group that wants it public for a portfolio can make it
public after grades are published.

### Build and test

```bash
conda activate programming

cmake -S . -B build -G Ninja             # AddressSanitizer + UBSan, the default
cmake --build build
ctest --test-dir build --output-on-failure

cmake -S . -B build-tsan -G Ninja -DCP1_SANITIZE=thread   # ThreadSanitizer: a second build
cmake --build build-tsan && ctest --test-dir build-tsan --output-on-failure
```

Everything fails at first. That is the point of C1.

When the library passes, run the system in three terminals:

```bash
./build/exchange --port 9000 --md-port 9001
./build/bot --name ana  --port 9000
./build/bot --name ben  --port 9000
```

| Path | What is there |
|---|---|
| `include/exchange/*.h` | the contract: **read it, do not change it** |
| `src/book.c`, `protocol.c`, `net.c`, `queue.c` | C1 stubs: yours |
| `src/exchange/main.c` | exchange skeleton: argument parsing, signals and shutdown order are done; TODOs mark the rest |
| `src/bot/main.c` | bot skeleton: `bot_buy`/`bot_sell`/`bot_cancel` and the `Strategy` callback table |
| `tests/` | public tests. **Add your own** (and add them to `PUBLIC_TESTS` in `CMakeLists.txt`) |
| `REPORT.md` | the report template |
| `.github/workflows/ci.yml` | the green/red tick on every push |

Split the exchange into more files as it grows (`engine.c`, `risk.c`,
`marketdata.c`...) and add them to `CMakeLists.txt`. A 1,500-line `main.c` will
cost you code-quality marks.

---

## 7. Milestones

| Date | Session | Milestone | What is checked |
|---|---|---|---|
| Thu 29 Oct | 20 | **Groups registered** on Blackboard | names, GitHub usernames, who owns what (section 6) |
| Thu 12 Nov | 24 | **Design review** (in class) | a 1-page architecture: threads, what each lock protects, who frees what |
| Thu 12 Nov, 23:59 | 24 | **Checkpoint 1** — tag `checkpoint-1` | C1: public tests pass under ASan and TSan |
| Tue 17 Nov | 25 | **Checkpoint 2** (in class, live) | two of your bots trade on your exchange over TCP; the trade appears in `trades.csv` |
| Thu 19 Nov | 26 | **Interop lab** | your bot on another group's exchange, and theirs on yours |
| **Wed 25 Nov, 23:59** | — | **Final submission** — tag `final` | code + `REPORT.md`. Nothing after this tag is graded |
| Thu 26 Nov · Thu 3 Dec | 28, 29 | **Presentations** (order drawn by lot) · **Tournament** on Thu 3 Dec | |

The second midterm is on Thu 5 Nov. Plan around it: `book.c`, `protocol.c` and
`queue.c` need nothing from the networking sessions, so they can be done
before the midterm (and are good revision for it). `net.c` needs Session 19
(Tue 27 Oct).

Tag a milestone on the commit you want checked, and push the tag:

```bash
git tag checkpoint-1 && git push origin checkpoint-1
```

The deadline applies to the **tag**: a tag pushed after the time shown is late.
To resubmit before the deadline, move the tag:
`git tag -f checkpoint-1 && git push -f origin checkpoint-1`.

---

## 8. Deliverables

### Code

The repository at the `final` tag. It must build from a fresh clone with the
three commands in section 6, with **no warnings**.

### `REPORT.md` (max. ~6 pages)

The template is in the repository. In short:

1. **Architecture.** Threads, the queue, who owns what memory, and a diagram.
2. **Design decisions.** Your book data structure and its complexity. Threads
   or `poll()` in the bot. At least one alternative you rejected, and why.
3. **Requirements status.** Which of C1–C5, S1–S5 and the stretch goals work,
   and known bugs.
4. **Testing.** What you tested beyond the public tests, and how. One bug that
   cost you time: the symptom, how you found it, the fix.
5. **Business memo** (1 page, written for a non-technical executive). Choose **one**:
   - **Knight Capital, 1 August 2012.** A deployment left old code running on
     one of eight servers and the firm lost about $440 million in 45 minutes.
     Which controls in your system (tests, sanitizers, risk limits,
     cancel-on-disconnect, a kill switch) would have limited the damage, and
     which would not?
   - **Maker-taker pricing.** Design a fee schedule for your exchange. Who
     gains and who pays? Use your own tournament P&L as evidence.
   - **The speed race.** IEX added a 350-microsecond "speed bump" to slow
     every order down on purpose. Is that fair to traders, or does it make
     the market worse? Use your latency measurements if you did X1.
6. **Contributions.** Who did what. Must agree with the Git history.
7. **AI usage log.** Every use of an AI tool, as described in section 10.

### Presentation (12 min + 5 min questions)

- 2 min — the business problem, for an audience that has never seen an order book
- 5 min — **live demo**: the exchange, several bots, the market data, Ctrl-C and a clean exit
- 3 min — one design decision and one bug story
- 2 min — what you would do with another month

**Every member speaks**, and any member may be asked about any part of the code.

### Tournament (Thu 3 Dec)

Every group's bot connects to one exchange run by the instructor, alongside
instructor-run liquidity bots, for a fixed number of minutes. Bots are ranked
by final P&L.

The ranking is **not graded**. What is graded: your bot stays connected, never
sends a malformed message, and the **position and cash** it reports at the end
match its row in the exchange's `eod.csv`. (P&L is not compared: it depends on
the closing price, which your bot only knows if its market data is perfect.)

---

## 9. Grading (100 points = 20 % of the course grade)

| Component | Points | How it is assessed |
|---|---|---|
| Checkpoints 1 and 2 | 10 | 5 each, on time and working |
| Core (C1–C5) | 30 | hidden tests on the library; a scripted end-to-end session against your exchange; your bot against the reference exchange |
| Standard (S1–S5) | 20 | 4 each |
| Stretch | 10 | depth and correctness, not quantity |
| Code quality and memory safety | 10 | no warnings; clean under ASan and TSan; every return value checked; sensible files and functions; no leaks at shutdown |
| Your own tests | 5 | tests that would catch real bugs, not tests that only run code |
| Report and business memo | 5 | includes a complete AI usage log (section 10) |
| Presentation and demo | 10 | |

**Individual marks.** The group mark is the starting point. It can go up or down
for an individual, based on the Git history, the contributions section, a
short confidential peer assessment, and the answers in the presentation Q&A.
A member with no meaningful commits can receive 0 for the project.

---

## 10. Rules

### AI tools: allowed, if you disclose them

The course AI policy forbids GenAI on graded work *unless the instructor
explicitly permits it for an activity*. **This project is that permission.**
You may use Copilot, ChatGPT, Claude and similar tools for code and for text,
under three conditions.

1. **Disclose every use, specifically.** Two places:
   - **In the commit.** Any commit containing AI-generated or AI-modified code
     or text ends with a trailer line saying which tool and what it did:
     ```
     Implement recv_all

     AI-assisted: Copilot Chat — first draft of the loop; we rewrote the EOF handling
     ```
   - **In the AI usage log**, section 7 of `REPORT.md`, one row per use: who,
     which tool, what you asked (paste or summarise the prompt), what you
     kept, what you changed, and how you checked it. Inline autocompletion
     does not need one row per line, but list the files where you had it on.
2. **You own every line.** Any member may be asked to explain any line in the
   presentation Q&A, whoever or whatever wrote it. "The AI wrote that" earns
   no marks for that question. AI-written code is held to the same bar as
   yours: no warnings, clean sanitizers, tests.
3. **Undisclosed use is academic misconduct**, exactly as in the course policy.
   Disclosed use is **never** penalised by itself.

Facts in the business memo must be checked against a real source and cited,
whether or not an AI helped you find them. AI tools invent plausible numbers.

### Everything else

- **Other groups.** Talk about ideas and debug together during the interop
  lab: that is the point of a shared protocol. **Do not share code.**
- **Outside code.** The C standard library, POSIX, and OpenSSL (X4) only.
  Anything else, ask first.
- **Git.** Commit early and often, each member from their own account. Work on
  branches and merge into `main` through pull requests that another member
  reviews. A single "final commit" from one laptop is a red flag.

---

## 11. Advice

**Suggested split for 4 people** (pair up on the engine; it is the hardest part):

| Role | Owns |
|---|---|
| Matching engine | `book.c`, the engine thread, the order-id mapping, cancel-on-disconnect |
| Network | `net.c`, `protocol.c`, the accept loop and client threads, shutdown |
| Market data and risk | UDP feed, risk checks, `trades.csv`, end-of-day report |
| Trader | the bot, its accounting, the strategy, the tournament |

Everyone writes tests for their own part. Everyone reviews someone else's pull requests.

**Pitfalls you will probably hit:**

| Symptom | Cause |
|---|---|
| Works on localhost, breaks under load | `recv()` returned part of a message. Always use `recv_all`. |
| The exchange dies silently when a bot quits | `SIGPIPE`. The skeleton ignores it — do not remove that line. |
| $100.01 (`10001`) arrives as `287768576` | Byte order. You `memcpy`'d an integer instead of shifting. |
| A hang on Ctrl-C | A thread blocked in `recv` or `queue_pop` that nobody woke. Read the shutdown order in `src/exchange/main.c`. |
| A FILL arrives before its ACK | The engine sent from two places without an order. Send everything for one order from the engine thread. |
| TSan: "data race" on a client's socket | Two threads write to the same fd — usually a client thread answering LOGIN itself. Route **every** reply through the engine thread. |
| The bot's P&L disagrees with the exchange's | Cash updated in the strategy instead of the bot core, or a missing partial fill. |
| Fine with 3 bots, the exchange crawls with 30 | A bot reads one message per wake-up and falls behind the market data. Its TCP buffer fills and the engine waits on it. Read **everything** waiting each time. |

**On macOS** (most of you): ASan works with the course toolchain, but
LeakSanitizer does not on Apple Silicon, so leaks show up only on Linux. If
the TSan build fails to link on your Mac, tell the instructor. Grading runs
on Linux: test there before the deadline (ask if you have no Linux machine).

Office hours: T5.20, IE Tower, 9:00–18:00 whenever there is no class. Bring
your design to office hours **before** Checkpoint 2, not after.
