# Super GUI App Builder - no-LLM edition

The same app as the main edition, with every feature kept, except that it uses **no language model**. Its AI data assistant is a **built-in analysis engine** made for this edition. It needs no model files and no downloads, and nothing leaves the PC. It runs on any PC that runs the app, and answers in a fraction of a second. *Design with AI* is left out of this edition.

**Download (Windows, one file, refreshed after every build of `main`):**
[SuperGUIAppBuilder-NoLLM-edition-windows-x64.zip](https://github.com/monster7140/superappbuilder/releases/download/windows-latest/SuperGUIAppBuilder-NoLLM-edition-windows-x64.zip).
Unzip it and run `SuperGUIAppBuilder.exe`.

## What the built-in analysis engine does

You type a question in your own words, spelling mistakes included. The engine handles it in four steps:

1. **Spelling.** Misspelled table, column and value names are matched to your data (`regoin` → Region, `est` → East, `chicgo` → Chicago). Misspelled question words are fixed too (`averge`, `whcih`, `mny`, `totl`).
2. **Understanding.** Rules, fuzzy matching and a small scoring model work out:
   - **The table and columns you mean.** This includes names of several words, plurals and synonyms: *revenue* or *sales* means the amount column, *units* means quantity, *rep* or *salesperson* means Sales_Rep, *client* means customer.
   - **What to work out:** a total, average, median, count, number of different values, highest or lowest.
   - **Groups:** *by region*, *per month*, *per quarter*, *by weekday*.
   - **Rankings:** *which product sold the most*, *top 5*, *bottom 3*, *biggest order*.
   - **Filters:** *in the east*, *not north*, *east and west*, *over 3000*, *between 100 and 500*, *more than 10 units*, *without a sales rep*.
   - **Dates:** *in March 2024*, *in Q2*, *last month*, *the last 3 months*, *since October*, *from 2024-03-01 to 2024-05-31*. "Last month" means the latest month **in the data**.
3. **One read-only SQL query** is built from that plan and run on SQLite, so every number comes from your data.
4. **The answer is written from templates**, with context worked out from the data:
   - the share of the total and the comparison with the overall average
   - the runner-up and the other end of a ranking
   - how many rows were left out because a name was missing
   - values written in different ways (`east ` counted as East, and you are told)
   - the trend direction and how well a straight line fits it

Classic statistics and machine-learning methods do the "AI" work:

| Question | Method |
|---|---|
| *forecast sales for the next 3 months*, *predict next month revenue* | Least-squares trend line with R², and a likely range (±1.96 × the residual standard error). When the line fits weakly, it is blended with the recent level, and the answer says so. |
| *is there a correlation between quantity and amount*, *what affects the amount* | Pearson correlation, with its strength in plain words, the strongest pair first. |
| *find unusual amounts*, *outliers in unit price* | IQR rule (1.5 × IQR), most extreme values first, and the rows behind them. |
| *statistics of amount*, *median amount* | Count, total, mean, median, standard deviation, quartiles, minimum, maximum and missing values. It also says when a few large values pull the average up. |
| *compare east and west*, *share of sales by region* | Grouped totals with a Share % column, and the ratio between the highest and the lowest. |
| *and in the south?*, *what about by product* | Follow-up questions: the plan of the previous question is changed instead of starting again. |
| *analyse the sales table*, *find red flags*, *critical issues*, *recommendations*, *top performers*, *trends* | The ready-made analyses (all computed from SQL and the analyzer), with a short summary of the key points at the top. |

The engine says so honestly when it can't answer:

- **Off-topic questions are refused:** poems, news, weather, sports, jokes, general knowledge.
- **Missing data gets a clear alert:** *profit margin* or *cost* when no column holds them, or *customers* when the app's tables have no customer data.
- **A value that doesn't exist gets a clear alert,** with the real values listed (*region mars*).
- **A filter that matches nothing gets a clear alert** (*sales in 2019*).

Exported apps include the same engine. Their AI Assistant widget works on any PC with nothing extra next to the program.

## Sign-in

Sign-in works in this edition exactly as in the main one (same code): *Form → Add login screen*, salted PBKDF2-SHA256 password hashes, lockout after wrong passwords, roles per form, the Login Panel, User Manager and User Menu widgets, and the `auth` object in all seven languages. See [Sign-in and user accounts](../README.md#sign-in-and-user-accounts). The release's full example .exe is the Sales Manager with sign-in (demo accounts `admin` / `Admin-2024!`, `demo` / `Demo-2024!`, `viewer` / `Viewer-2024!`).

## QR codes

The QR Code widget, the `qr` object and reading codes from pictures work as in the main edition, in black and white and in color. The webcam is left out here, like face sign-in. See [QR codes](../README.md#qr-codes-black-and-white-and-color).

## How it is checked

- `tests/smart_eval.py` asks 74 questions (most of them misspelled) and compares every answer with ground truth computed in SQL. It runs against the builder and against an exported app on a clean Windows PC in CI, and **every question must pass** (the engine is deterministic). The main edition's question set (`../tests/ai_eval.py`, 27 questions) is run as well.
- `tests/test_smartengine.cpp` holds the unit tests: the statistics, the spelling of keywords, answers, follow-ups, forecasts, read-only SQL even for "delete ..." or injection attempts, and the action summaries.
- The rest of the app runs the same unit tests as the main edition. The tests that need a language model are skipped.

## Building

```
cmake -S no-llm-edition -B build-nollm -DCMAKE_BUILD_TYPE=Release
cmake --build build-nollm
cd build-nollm && ctest
```

The programs are built in `build-nollm/sgab/`. Building the main folder with `-DSGAB_NO_LLM=ON` gives the same result. The edition shares all of its code with the main edition, so it gets every fix and feature automatically. Only the language-model parts are compiled out:

- the llama-server engine and the model detection
- the model menu and the AI pack in exported apps
- *Design with AI*

`src/smartengine.cpp` takes their place. CI builds this folder on Windows (Qt 5.9, MSVC) and on Linux after every push.
