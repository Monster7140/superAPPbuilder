# Super GUI App Builder

**Design your own Excel data-management apps visually, script them in seven languages, analyze and report the results, and export them as stand-alone executables. Everything works offline.**

Built with Qt 5 (Qt 5.7 or newer, C++11). The builder reads and writes `.xlsx` files itself, so Excel does not need to be installed. All data lives in a local SQLite database.

## Downloads (Windows, one zip each, rebuilt after every build of `main`)

| Edition | Download | AI data assistant |
|---|---|---|
| **LLM edition, AI models included** (recommended) | [SuperGUIAppBuilder-Qt5.9-windows-x64.zip](https://github.com/monster7140/superappbuilder/releases/download/windows-latest/SuperGUIAppBuilder-Qt5.9-windows-x64.zip) | The whole built app with the two small offline models trained for it (`sgab-designer` for *Design with AI*, `sgab-analyst` for the AI data assistant) already in `ai\models`. Unzip and run `SuperGUIAppBuilder.exe`: no install, no internet. |
| **LLM edition, without model files** | [SuperGUIAppBuilder-LLM-edition-no-models-windows-x64.zip](https://github.com/monster7140/superappbuilder/releases/download/windows-latest/SuperGUIAppBuilder-LLM-edition-no-models-windows-x64.zip) | Local language model (llama.cpp). Put the `.gguf` files of a model from the [ai-pack release](https://github.com/monster7140/superappbuilder/releases/tag/ai-pack) into `ai\models`; the app picks the best model the PC can run. |
| **No-LLM edition** ([folder `no-llm-edition`](no-llm-edition/README.md)) | [SuperGUIAppBuilder-NoLLM-edition-windows-x64.zip](https://github.com/monster7140/superappbuilder/releases/download/windows-latest/SuperGUIAppBuilder-NoLLM-edition-windows-x64.zip) | Built-in analysis engine (statistics, rules, fuzzy matching, trend lines, correlation, outlier detection). No model and nothing to download. *Design with AI* is not included. |

All downloads are in the [windows-latest release](https://github.com/monster7140/superappbuilder/releases/tag/windows-latest). The [full-offline release](https://github.com/monster7140/superappbuilder/releases/tag/full-offline) has everything in one download: the build, every model (the two trained models plus the general 2B, 4B and 9B models) and the source code.

![Designer](docs/screenshots/designer.png)

![Designer in dark mode](docs/screenshots/designer_dark.png)

![Rulers in centimeters, guide lines and a measured distance](docs/screenshots/rulers.png)

---

## What it does

| Area | What you get |
|---|---|
| **Excel → SQLite** | Import any number of workbooks and sheets (`.xlsx`, `.xlsm`, `.csv`, `.tsv`). The importer finds the header row (it skips title rows and blank rows), cleans up column names, detects column types (integer, real, date, datetime, text) and converts numeric text such as `1,234.50`, `45%` or `$12`. Choose *replace* or *append* (append adds new columns automatically). Each table remembers the file and sheet it came from. For irregular sheets: a **cell range** (`B4:H200`), **multi-row headers** (`2024` above `Q1` becomes `2024_Q1`), **merged cells** filled down or across, empty columns skipped, **stop at the first blank row** (notes below a table), and **combine many tabs from many files into one table** with `_file` / `_sheet` columns. |
| **Visual designer** | A WYSIWYG form designer like Qt Designer. Drag widgets from the palette, move them, resize with 8 handles, snap to the grid, rubber-band select, align and distribute, bring to front or send to back, copy, paste and duplicate, use the keyboard, and undo or redo. A project can have several forms, and each form shows live data from the database while you design. |
| **Rulers, guides and measuring** | Rulers along the top and the left of the form show pixels, millimeters, centimeters, inches or points (click the unit in the corner). They mark the mouse and the selected widgets. Drag from a ruler onto the form for a **guide line**: widgets stick to it when moved or resized (Shift puts it on the ruler's ticks, a double-click on the ruler asks for an exact position, dragging it off the form removes it). Guides are saved with the project, can be undone and never show in the running app. *Form → Measure distances* (Ctrl+Alt+M) measures width, height, diagonal and angle between any two points, sticking to widget edges. Ctrl+Alt+R shows or hides the rulers. |
| **Design with AI (for non-programmers)** | *Form → Design with AI* (Ctrl+Shift+D, toolbar *Design with AI*): describe the form in your own words, spelling mistakes included (*"form to add new custmers with name, city and credit limt, name is requird, and a list of them with serch"*). The designer builds it with **your real tables and columns**: the widgets, the layout, the data bindings and the **working handler code** (saving a record with required-field checks, clearing the boxes, deleting the selected row after asking, filters that narrow the grid, cards and charts together, calculated values such as `[Quantity] * [Unit_Price]`). You see a **live preview with your data**, a plain-language list of what each part does, the code (in any of the seven languages) and the layout code. Refine it by chatting (*"add a delete button"*, *"make the chart a pie"*, *"make city required"*, *"call it 'Customer desk'"*), step back with *Undo last change*, **Try it** as a running app on a copy of your data, then **Apply to my app**; *Undo applied design* restores the forms and code. Existing forms can be changed too (hand-made widgets keep their place). With the offline AI pack (the same local llama.cpp engine, model and settings as the AI data assistant) a local model writes the design; without it (weak PC, AI turned off) a built-in designer understands the common requests at once. Either way the model only writes a small JSON *app spec* that is forced into a JSON schema by a grammar, and every name, widget type, property, SQL condition, calculation and piece of code is checked and repaired against the widget registry and the database before anything is shown, so the result is always a working form. |
| **64 widgets** | Basic: Label, Button (variants primary, secondary, outline, text, success, danger, warning, with an icon), Image, Progress Bar, Timer, LCD Number, Hyperlink. Input: Text Box, Multi-line Text, Integer Box, Number Box, Check Box, Option Button, Drop-down List, List Box, Date Picker, Time Picker, Date-Time Picker, Calendar, Slider, Dial, Toggle Switch, File Picker, **Rating**, **Color Picker**, **QR Scanner**. Layout: Group Box, Panel, Line, **Card**. Data: **Data Grid**, **Record Navigator**, **Chart** (bar, horizontal bar, line, area, pie), **KPI Card**, **Search Box**, **Pivot Table** (rows × columns with sum/avg/count/min/max and totals), **Tree View** (grouped by columns), **Gauge**, **Card List**, **AI Assistant**, **Table Manager**. Display: **Tags / Chips**, **Badge**, **Avatar**, **Icon**, **Alert**, **Progress Ring**, **Busy Indicator**, **Timeline**, **QR Code**. Navigation: **App Bar**, **Tab Bar**, **Steps**, **Breadcrumb**, **Accordion**. Excel and reports: **Spreadsheet** (Excel files shown directly, see below), **Excel Import Button**, **Excel Export Button**, **Report Button**, **Report View**, **Output Console**. Security: **Login Panel**, **User Manager**, **User Menu** (see [Sign-in](#sign-in-and-user-accounts)). |
| **Modern widgets** | The Display, Navigation and new Data widgets give exported apps a modern look without any styling work: rounded **tags / filter chips** (single or multi select, removable, add by typing), status **badges** (soft, filled, outline, dot), **avatars** with initials or a picture and an online dot, 400 line **icons** (Lucide), closable **alerts**, **progress rings**, **busy indicators**, **timelines**, shadowed **cards**, a gradient **app bar** with action buttons, **tabs, pills or a segmented control**, a **stepper** for wizards and order status, **breadcrumbs**, an **accordion**, a **star rating** and a **card list** with avatars, subtitles and values. Every one works in the designer (with live data), from code in all seven languages (`tags1.selected`, `badge1.variant = "success"`, `steps1.current = 2`, `list1.set("bindQuery", ...)`, events such as `tags1_changed(value)`, `tab1_changed(text, index)`, `list1_selected(title, index, row)`, `bar1_action(text)`), in the two-way layout code, in Design with AI (*"a page with an app bar, tags by region, a card list and a progress ring"*, typos included) and in the exported .exe. Lists, rings, badges, timelines and card lists can be bound to a SQL query; tags and tabs can be filled from a column. The *Team* form of the example app shows them working together. |
| **Pages, windows and dialogs** | An app can be one main window that turns its pages like a website, open more windows next to it, and ask things in **pop-up dialogs**, from a button without code or from any of the seven languages. Every page can share a **sidebar** or a **menu at the top** with drop-down menus, with **Back and Forward**. [Details](#pages-windows-and-dialogs). |
| **Tables like Excel** | Data Grids filter, sort, total, calculate, format, undo, copy, paste and fill like Excel; the Spreadsheet widget calculates about 190 Excel functions; a Table Manager lets the users of an app make their own tables. [Details](#tables-like-excel). |
| **Spreadsheet widget** | Shows Excel workbooks as they are: one or **many files** at once (`filePath` = `a.xlsx;b.xlsx;c.csv`), **every tab** of each file, merged cells, formulas, number formats, fonts and colours. Cells can be edited, the workbook saved back to `.xlsx`, and any tab sent to SQLite as a table. It can also show any table or custom sheet (`bindTable`). Code: `ss.load([...])`, `ss.sheets()`, `ss.selectSheet("Budget")`, `ss.cell("B2")`, `ss.setCell(2, 4, 999)`, `ss.rowCount()`, `ss.toTable("Budget2026")`, `ss.save(path)`. |
| **Code controls the UI** | Code is not limited to the widgets you drew. From any of the seven languages it can **create, change, move and remove** widgets while the app runs: `app.createWidget("Button", "btnNew", x, y, w, h, {text: "Go"})`, `b.x = 200`, `b.fontSize = 14`, `k.set("bindQuery", "SELECT ...")`, `app.removeWidget("btnOld")`. Widgets created by code are bound to data and fire their own handlers (`btnNew_clicked`). |
| **Two-way layout code** | The *Layout code* tab under the designer shows the current form as code: `add("Button", "btnSave", 24, 16, 120, 32, {text: "Save"})`. Move or edit a widget in the designer and the code is rewritten. Edit the code (loops, variables and maths are allowed) and press *Apply* (Ctrl+Return) to rebuild the form; deleting a line deletes the widget. Pending edits are applied before Run and Save, and Undo works across both. |
| **Custom sheets** | *Data → Design custom sheet* builds your own sheet from imported Excel data: choose and order columns from tables that came from **different files and tabs**, join tables, add **Excel-style formulas** (`=ROUND([Amount]*1.2, 2)`, `=IF([Qty]>10, "Big", "Small")`, `=[First] & " " & [Last]`, `=YEAR([Date])`, `=SUM([Amount])` to group), filter, sort and limit, with a live preview. The result is a normal table that every widget and every language can use and that exports to Excel. Its definition is kept in the database, so it is rebuilt when the data is re-imported (also inside exported apps). From code: `db.buildSheet({...})`, `db.rebuildSheets()`. |
| **VBA macros on sheets** | VBA (and the other languages) can work on sheets like Excel: `Worksheets("Budget").Range("A1").Value`, `Cells(r, c)`, `ActiveSheet`, `UsedRange`, `Cells(Rows.Count, 1).End(xlUp).Row`, `Offset`, `Resize`, `ClearContents`, `For Each c In Range("B2:B20")`, `Application.Run "Macro"`. A worksheet is a tab of a Spreadsheet widget or a table (imported or custom sheet; writes go to the database). The **Macros** toolbar button (*Run → Macros*, Alt+F8) lists every macro to run, edit or create, and a Button can run one directly (`action = runMacro`; double-click such a button in the designer to jump to its macro code). |
| **Data binding** | Widgets stay in sync with SQLite. A Data Grid edits a table directly. Text and number fields show the *current record* of a table and save your edits. Selecting a grid row moves the current record for every bound field and navigator. KPI cards, charts and labels bound to a SQL query refresh whenever the data changes, whether the change comes from a grid edit, a script or an import. A Search Box filters a grid as you type. |
| **Light and dark mode** | A Material-inspired, clean look in both modes with the **Inter** typeface built in (the same crisp text on every PC) and a refined indigo palette: a header bar with the main actions (gradient *Design with AI*, *Run*), a navigation rail (Design, Data, AI), panels as rounded cards, a categorised widget palette with search and coloured icon tiles, one family of line icons (Lucide), a dotted design canvas with a soft page shadow, rounded inputs and buttons, slim scroll bars and soft colours that are easy on the eyes. *View → Theme* chooses **Light**, **Dark** or **Same as Windows** (follows the Windows app colour setting); the moon/sun button at the right of the tool bar (Ctrl+Shift+T) switches at once, without a restart, and the choice is remembered. Every panel follows: designer, code editor (its own syntax colours per mode), data workspace, AI assistant, AI designer and all dialogs; on Windows 10/11 the title bar turns dark too. The forms you design keep their own look in both modes, so what you design is exactly what your app shows. Exported apps follow the user's Windows setting for their window frame. |
| **Convert code between languages** | Pick another language for a module in the *Language* box and its code is converted right away: JavaScript, Python, VBA, C#, Java, C++ and R in every direction. Ctrl+Z straight after goes back. If the code cannot be read (for example it has a syntax error) it stays exactly as it is and a short note says why. Handlers keep their names, so widgets stay connected; comments are kept. Statements with no equivalent in the target (for example a Python `lambda` or list comprehension when converting to VBA) are kept as `TODO` comments with the original line and listed, so nothing is lost. Converted VBA macros also run in Python: `Worksheets("RegionSummary").Cells(r, 5).Value` works there too. R code that works on whole vectors and data frames stays exact: those lines call the same R functions in the new language (`RLang.quantile(amount)`, in Python `js.RLang.quantile(amount)`). |
| **Code panel** | Write the code in **JavaScript, Python, VBA, C#, Java, C++ or R**. Each script module can use a different language, and all modules share the widgets, the database and global functions. The editor works like VS Code in every language: suggestions while you type (`db.`, `grid1.`) with the parameters and a description of each call, **snippets** with fields you fill in with Tab (type `dbq`, `fore`, `msg`... and press Tab, or Ctrl+J for the list), a searchable snippet explorer, folding, find and replace, matching brackets and line commands. [Details](#the-code-editor-vs-code-style). *Code blocks* inserts ready-made code for Excel, database, widget, chart and report tasks in the module's language. *Event handler* creates a handler or jumps to it. *Check* reports errors with line numbers, and *Show JavaScript* shows how a module was translated. |
| **Script API** | `app` (messages, input, file dialogs, forms, status), `db` (query, exec, insert, update, remove, transactions, current record), `excel` (read sheets, import, export tables or queries, write several sheets, export back to the source layout), `analysis` (statistics, outliers, correlations, insights, recommendations), `report` (KPIs, tables, charts, analysis, then show, save as HTML or save as PDF), plus every widget by name (`grid1.setFilter(...)`, `chart1.setData(...)`, `lblTotal.text = ...`). |
| **Run, analyze, report** | Press F5 to run the app. The *Output* window shows `print()` output and errors (double-click an error to jump to its line), and the *Immediate* window evaluates code against the running app. Every app can produce an analysis report with an overview, per-column statistics, outliers, duplicates, inconsistent spellings, correlations, plain-language insights and **recommendations**. Reports can be saved as one self-contained HTML file or as a PDF, or printed. |
| **Sign-in and user accounts** | *Form → Add login screen* puts a sign-in screen in front of the app: nothing else can be seen until someone signs in. Passwords are stored only as salted **PBKDF2-SHA256** hashes (600,000 iterations), repeated wrong passwords lock the account, each form can be limited to **roles** (`admin`, `manager`, ...), and administrators manage the users in the app itself. In the LLM edition people can also create an account and then sign in with their **face** (any webcam, fully offline) or **fingerprint** (Windows Hello). Works in the designer, in the exported .exe and in both editions. [Details](#sign-in-and-user-accounts). |
| **Export as one .exe** | *File → Export app as executable* makes **one single .exe file**, with no DLLs or folders next to it. The file holds your app (forms, scripts and optionally the database), the runtime player, the Qt DLLs and plugins, the Visual C++ runtime and, if the app has Python modules, a portable Python, all compressed. On its first start it unpacks itself once into the user's local app-data folder (`%LOCALAPPDATA%\SGAB Apps\<app>`), which takes a few seconds; later starts are immediate. A new export unpacks into a new folder, so it never runs old files. The app copies its database to the user's data folder, so every user keeps their own data. Copy the .exe to any Windows PC: it runs without Qt, without the builder, without an installer and without internet. Untick *One single .exe file* (or pass `--folder`) to get the program plus its runtime files in a folder instead. |

### Screenshots

| The modern widgets in the designer (Team form) | The Team form running: click a person, everything follows |
|---|---|
| ![Designer, Team form](docs/screenshots/designer_team.png) | ![Team form running](docs/screenshots/running_team.png) |
| **Dark mode: running app** | **Dark mode: AI app designer** |
| ![Running app, dark](docs/screenshots/running_app_dark.png) | ![AI designer, dark](docs/screenshots/ai_designer_dark.png) |

| Designer with the code panel (VBA module) | Data workspace |
|---|---|
| ![Code](docs/screenshots/designer_code.png) | ![Data](docs/screenshots/data.png) |
| **Two-way layout code under the designer** | **Import options for irregular sheets** |
| ![Layout code](docs/screenshots/layout_code.png) | ![Import](docs/screenshots/import_options.png) |
| **Workbook shown directly, custom sheet, VBA macro, pivot, tree** | **Designing a custom sheet** |
| ![Sheets](docs/screenshots/sheets_and_macros.png) | ![Sheet builder](docs/screenshots/sheet_builder.png) |
| **VBA macro code (module SheetMacros, Sub MarkTargets)** | **Macros dialog (toolbar Macros or Alt+F8)** |
| ![Macro code](docs/screenshots/macro_code.png) | ![Macros](docs/screenshots/macros_dialog.png) |
| **Before running the macro** | **After clicking "Mark targets (macro)"** |
| ![Before](docs/screenshots/macro_before.png) | ![After](docs/screenshots/macro_after.png) |
| **The VBA macro module switched to Python** | **The converted Python macro run in the app** |
| ![Converted](docs/screenshots/converted_code.png) | ![Converted run](docs/screenshots/converted_macro_run.png) |
| **Design with AI: a form described with typos, then "add a delete buton"** | **What each part does, in plain words** |
| ![AI designer](docs/screenshots/ai_designer.png) | ![AI explain](docs/screenshots/ai_designer_explain.png) |
| **The generated working code** | **"Try it": the form saving a record (on a copy of the data)** |
| ![AI code](docs/screenshots/ai_designer_code.png) | ![AI try it](docs/screenshots/ai_try_it.png) |
| **"sales dashbord with totl amount and a chart by regoin", then "make the chart a pie"** | **Applied to the app** |
| ![AI dashboard](docs/screenshots/ai_dashboard.png) | ![AI applied](docs/screenshots/ai_applied.png) |
| **The running app** | **Analysis report with recommendations** |
| ![Running app](docs/screenshots/running_app.png) | ![Report](docs/screenshots/report.png) |
| **Per-table analysis in the designer** | **The exported stand-alone app** |
| ![Analysis](docs/screenshots/analysis.png) | ![Exported](docs/screenshots/exported_app.png) |

These screenshots were generated by the builder itself (`SuperGUIAppBuilder --screenshots docs/screenshots examples/sales_manager.sgab`) and are regenerated by CI.

### Example apps

*File → Open example* lists complete apps to try, change and export. Their sample dates move to the current day at the first start, so nothing looks out of date.

| Example | What it does | Languages |
|---|---|---|
| **Customer Desk** | **Sidebar app with several windows**: customers, deals and tasks; each customer opens in a window of its own, new and changed records in pop-up dialogs, notes in a window that stays open | JavaScript, VBA |
| **Book Shop** | **Works like a website**: a menu at the top with drop-down menus, a page for every book, Back and Forward, a basket and an order dialog | JavaScript, C# |
| **Window Gallery** | The same pop-up dialog opened **from all seven languages**, and pages, windows and dialogs without any code | all seven |
| **Stock Manager** | Products with search and category chips, goods in and out with a history, low-stock warnings, a dialog for new products, the history of a product in a second window, a reorder list per supplier that is booked in with one click, stock report, Excel import and export | JavaScript, VBA |
| **Invoice Studio** | Invoices with open, overdue and paid status, a window with three steps for new invoices with tax, dialogs for payments and customers, a printable invoice saved as PDF, customers with their own chart and timeline | JavaScript, C# |
| **Project Tracker** | A task board (to do, in progress, done), a dialog for new tasks, progress per project, planned and spent hours, and a balance check that suggests who could take over a task | JavaScript, Python |
| **Time Clock** | Clock in and out after signing in with **face, fingerprint or password**; own hours per day, week and month; managers see who is in, correct entries in a dialog and export the time sheet | JavaScript |
| **Event Check-in** | **QR codes**: guests are let in by scanning a black-and-white or colored ticket or a three-layer color badge; tickets and badges for every guest; a welcome window for a second screen; a code maker for any text with colors, shapes and a logo | JavaScript, C# |
| **Table Studio** | Tables that work like Excel: an order list with filters, totals, a calculated column, drop-down lists and colour rules, a budget with live formulas, and a page where users make their own tables | JavaScript |
| **Sales Manager** | Dashboard, record editor, reports, sheets with VBA macros, AI insights | all seven |
| **Sales Manager with sign-in** | The same app behind a login screen, with roles and user management | all seven |

| Customer Desk: a customer in its own window | Customer Desk: editing in a pop-up dialog |
|---|---|
| ![Customer window](docs/screenshots/example_customer_desk_window.png) | ![Customer dialog](docs/screenshots/example_customer_desk_dialog.png) |
| **Book Shop: the start page with the shared menu** | **Book Shop: the page of a book** |
| ![Book Shop](docs/screenshots/example_book_shop.png) | ![Book page](docs/screenshots/example_book_shop_book.png) |
| **Window Gallery: a second window and a dialog opened from Python** | **Customer Desk: home** |
| ![Window Gallery](docs/screenshots/example_window_gallery_dialog.png) | ![Customer Desk](docs/screenshots/example_customer_desk.png) |

| Stock Manager: overview | Stock Manager: products and bookings |
|---|---|
| ![Stock overview](docs/screenshots/example_stock.png) | ![Stock products](docs/screenshots/example_stock_products.png) |
| **Invoice Studio: money in, money due** | **Invoice Studio: an invoice, ready for PDF** |
| ![Invoices home](docs/screenshots/example_invoices.png) | ![Invoice](docs/screenshots/example_invoices_view.png) |
| **Project Tracker: the board** | **Project Tracker: progress** |
| ![Board](docs/screenshots/example_projects.png) | ![Projects](docs/screenshots/example_projects_progress.png) |
| **Time Clock: my time** | **Time Clock: the team** |
| ![My time](docs/screenshots/example_time_clock.png) | ![Team](docs/screenshots/example_time_clock_team.png) |
| **Event Check-in: a color badge was scanned** | **Event Check-in: tickets and badges** |
| ![Check-in](docs/screenshots/example_event_checkin.png) | ![Tickets](docs/screenshots/example_event_checkin_tickets.png) |
| **Table Studio: orders** | **Table Studio: a budget with formulas** |
| ![Orders](docs/screenshots/example_tables_grid.png) | ![Budget](docs/screenshots/example_tables_formula.png) |

The forms of an app fill the window: in a larger or maximized window the columns get wider and the tables, charts and lists get taller. *Project settings → Stretch the forms to fill larger windows* turns this off.

---

## Pages, windows and dialogs

Each form has the property **opensAs** (click an empty spot of the form to see it):

* **page**: shown in the main window; the next page takes its place, like on a website.
* **window**: a window of its own that stays open next to the others.
* **dialog**: a pop-up window; the app waits until it is closed.

**Make a pop-up dialog in three steps**

1. *Form → Add pop-up dialog* makes a small form with **OK** (Enter) and **Cancel** (Esc). Drag your fields onto it, for example a text box `txtName`.
2. On your page, add a button and set its `action` to `showForm` and its `actionArg` to the dialog. Run: it pops up. No code is needed.
3. To use what was typed, open it from code instead. `openDialog` waits and returns the `actionArg` of the button that closed it, or nothing after Cancel, Esc and the X:

```js
// JavaScript
if (app.openDialog("Dialog1") === "ok") lblHello.text = "Hello " + txtName.text;
```
```python
# Python
if app.openDialog("Dialog1") == "ok":
    lblHello.text = "Hello " + txtName.text
```
```vb
' VBA
If app.OpenDialog("Dialog1") = "ok" Then lblHello.Text = "Hello " & txtName.Text
```
```csharp
// C#
if (app.OpenDialog("Dialog1") == "ok") lblHello.Text = "Hello " + txtName.Text;
```
```java
// Java
if ("ok".equals(app.openDialog("Dialog1"))) lblHello.setText("Hello " + txtName.getText());
```
```cpp
// C++
if (app.openDialog("Dialog1") == "ok") lblHello.text = "Hello " + txtName.text;
```
```r
# R
if (identical(app$openDialog("Dialog1"), "ok")) lblHello$text <- paste("Hello", txtName$text)
```

| To do this | Without code (a button's `action`) | From code |
|---|---|---|
| Turn to a page, open a window or dialog | `showForm` | `app.showForm(name, data)`, `app.openWindow(name, data)`, `app.openDialog(name, data)`, `Dialog1.show(data)` |
| Close a dialog or window | `closeForm` (`actionArg` = the result, empty = cancel) | `app.closeForm(result)`, `Dialog1.close(result)` |
| Go back or forward | `back`, `forward` | `app.goBack()`, `app.goForward()`, also Alt+Left and Alt+Right |
| Fill the fields each time | | the event `Dialog1_opened(data)` |
| Check the fields before it closes | | in the click of the OK button or in `Dialog1_closing`: `app.keepOpen()` |
| React after it closed | | the event `Dialog1_closed(result)` |

A dialog can open another dialog on top of it. Closing the main window asks the open windows first, and signing out closes them.

**One menu for every page.** *Project settings → Navigation* chooses tabs, a **sidebar** (it folds to its icons), a **menu at the top** or none, with **Back and Forward** and a colour of your choice. The properties `icon`, `menuGroup` (a heading in the sidebar, a drop-down menu at the top) and `inMenu` of a form place it there. Exported apps look and work the same.

## Tables like Excel

![Columns of a table](docs/screenshots/table_columns.png)

**Data Grid.** Bind it to a table with `bindTable`. The person using the app can then work as in Excel:

* **Filter and sort** from the arrow in each column title: tick values, or use a condition (*greater than*, *contains*, *between*, *top 10*). Sort on several columns with Shift+click.
* **Edit** in the cells, with drop-down lists, dates, check boxes and stars. Undo and redo (Ctrl+Z, Ctrl+Y), copy and paste blocks to and from Excel (Ctrl+C, Ctrl+V), drag the corner of a selection to fill, find and replace (Ctrl+F, Ctrl+H).
* **Totals row** (sum, average, count, minimum, maximum) that follows the filter, and a status line with the average, count and sum of the selected cells.
* **Columns**: freeze, hide, move, resize, format. The layout can be remembered for the next start.
* **Export** what is shown to Excel or CSV.

In the builder, press **...** beside `columnSettings` or `conditionalFormats` to set up the columns in a window. The same settings are plain text, one line per column or rule.

| Property | What it does |
|---|---|
| `columnSettings` | Title, type (text, number, badge, progress, rating, check box...), number format, total, width, drop-down list, formula and input checks per column |
| `conditionalFormats` | Colour rules, such as `Amount > 1000 : green bold`, `Amount : bar blue`, `Status = Late : red row` |
| `sort`, `frozenColumns` | The order at the start, and the number of columns that stay in view |
| `editable`, `allowAdd`, `allowDelete`, `allowCustomize` | What users may change |
| `sortable`, `filterButtons`, `showToolbar`, `showTotals`, `showStatusBar` | Which Excel-like tools are shown |
| `selectionMode`, `showId`, `showRowNumbers`, `showGridLines`, `alternatingRows`, `rowHeight`, `wrapText` | Selection and look |
| `rememberLayout` | Keeps widths, order, sorting and hidden columns for the next start |

Events: `selected`, `edited`, `cellEdited(row, column, value, before)`, `rowAdded(id)`, `rowsDeleted(count)`, `doubleClicked(row, column)`, `filtered(rows)`.

**Spreadsheet.** A formula bar, a name box, about 190 Excel functions (`SUMIFS`, `XLOOKUP`, `INDEX`, `FILTER`, `PMT`, `TEXT`...), references to other sheets, `$` references, a fill handle, AutoSum, sorting, merged cells, number formats, bold, colours, and rows, columns and sheets that can be added, renamed and removed. Click cells while you type a formula to put in their address. Formulas and formats are kept when a workbook is opened and saved as `.xlsx`. `showFormulaBar` and `showToolbar` turn the tools off. Charts, pivot tables and macros inside an Excel file are not shown and are not kept when the file is saved.

**Table Manager.** Gives the users of an app their own tables: make a table, add, rename, retype and remove columns, import an Excel file, and edit the data. `tables` limits it to certain tables, and `editable`, `allowStructure` and `allowImport` set what users may do.

![Table Manager](docs/screenshots/example_tables_manager.png)

**From code** (all seven languages; rows count from 1):

```js
grid1.filterColumn("Status", "Late");
grid1.sortBy("Amount desc, Name");
app.setStatus(grid1.total("Amount", "sum"));
grid1.highlight("Amount > 1000 : green bold");
grid1.exportTo("late.xlsx");

ss.setCell("B10", "=SUM(B2:B9)");
ss.setFormat("B2:B10", {format: "$#,##0", bold: true});
```

In VBA macros, `Range("C2:C9").Formula = "=A2*B2"`, `.Font.Bold`, `.Interior.Color` and `.NumberFormat` work as in Excel.

---

## The code editor (VS Code style)

The code panel is a full code editor, the same in **JavaScript, Python, VBA, C#, Java, C++ and R**. It knows the app's API and the widgets of your forms, and it works fully offline.

| Suggestions while typing: `db.q` shows `query(sql, params?)`, what it returns and what it does | A snippet: `dbq` + Tab, the fields are filled in with Tab (here in VBA) |
|---|---|
| ![Suggestions](docs/screenshots/code_suggest.png) | ![Snippet](docs/screenshots/code_snippet_vba.png) |
| **Members of a widget follow its type (`gridSales.` is a data grid)** | **Parameter info while you type the arguments** |
| ![Widget members](docs/screenshots/code_widget_members.png) | ![Parameter info](docs/screenshots/code_parameter_info.png) |
| **Ctrl+J: every snippet with a preview (dark mode)** | **Find with all matches marked, folded functions** |
| ![Snippet list](docs/screenshots/code_snippet_list_dark.png) | ![Find and fold](docs/screenshots/code_find_fold.png) |
| **R: members after `$`, functions with dots, `#` comments** | **What that R module makes: *Reports → Statistics* in the Sales Manager** |
| ![R in the editor](docs/screenshots/code_suggest_r.png) | ![Statistics made in R](docs/screenshots/statistics_r.png) |

* **Suggestions (IntelliSense).** After `app.`, `db.`, `excel.`, `analysis.`, `report.`, `auth.` or a widget name and a dot, the list shows the methods and properties of that object, with their parameters, what they return and a short description. A data grid offers `setFilter` and `selectedRow`, a chart `setData`, a spreadsheet `cell` and `save`. Elsewhere it offers widgets, forms, tables, keywords, functions such as `MsgBox` or `Console.WriteLine`, words already in the file and snippets. Matching is fuzzy (`sfi` finds `setFilter`). Names follow the language: `db.query` in JavaScript, Python, Java and C++, `db.Query` in VBA and C#, `db$query` in R. Accepting a method puts its required parameters in as fields. Ctrl+Space opens the list at any time. Nothing pops up inside strings and comments.
* **Snippets.** About 40 snippets per language plus the ready-made code blocks: language constructs (`if`, `for`, `fore`, `while`, `func`, `try`, `switch`), dialogs (`msg`, `confirm`, `input`, `openfile`), database (`dbq`, `dbs`, `dbi`, `dbu`, `dbd`, `dbt`), Excel (`xlimport`, `xlexport`, `xlread`), widgets (`fillcombo`, `gridq`, `gridf`, `chartdata`, `newwidget`, `timer`, `handler`), reports (`report`, `insights`) and sign-in (`role`). Every widget of the project also gets a snippet for each of its events (`btnSave_clicked`). Type the prefix and press Tab (or pick it from the list). Tab and Shift+Tab move between the fields, a field used twice changes in both places, and Esc leaves the snippet. Every snippet is checked by the tests to translate and parse in its language, and the snippets that are statements are also run.
* **Snippet explorer.** The *Snippets* button shows a searchable list of all snippets beside the editor, with a preview. Double-click or *Insert at cursor* inserts one.
* **Editing.** Brackets and quotes close themselves (and wrap a selection), Enter between `{}` opens a block, Backspace removes an empty pair, matching brackets and other uses of the word under the cursor are highlighted, indent guides, folding (gutter arrows, Ctrl+Shift+[ and ]), hover over a call or a widget to see what it is, and a status line with line, column and language.

| Keys | Action |
|---|---|
| Ctrl+Space / Ctrl+J / Ctrl+Shift+Space | Suggestions / insert a snippet / parameter info |
| Tab, Shift+Tab, Esc | Next / previous snippet field, leave the snippet |
| Ctrl+/ | Comment or uncomment the lines (`//`, `#` or `'`) |
| Alt+Up / Alt+Down | Move the lines up or down |
| Shift+Alt+Up / Shift+Alt+Down | Copy the lines up or down |
| Ctrl+Shift+K, Ctrl+Enter, Ctrl+Shift+Enter | Delete the line, new line below, new line above |
| Ctrl+] / Ctrl+[ | Indent / outdent |
| Ctrl+F, Ctrl+H, F3, Shift+F3 | Find, replace, next, previous |
| Ctrl+Shift+[ / Ctrl+Shift+] | Fold / unfold (right-click: fold all, unfold all) |

## QR codes, black and white and color

Two widgets make and read QR codes in your apps, offline: **QR Code** (palette category *Display*) and **QR Scanner** (*Input*).

| Any text as a code, in your colors | A three-layer badge, scanned |
|---|---|
| ![Code maker](docs/screenshots/example_event_checkin_maker.png) | ![Scanned](docs/screenshots/example_event_checkin.png) |

**The three kinds** (property `colorMode`; the scanner reads all of them without a setting):

| Kind | What it is | Who can read it |
|---|---|---|
| `blackWhite` | The usual QR code, up to 2,953 characters | Every phone and scanner, and the QR Scanner widget |
| `color` | The same code in your colors: `codeColor`, fading to `codeColor2`, `eyeColor` for the corners, `backColor` | Phones, as long as the code is much darker than the background (the designer says when it is not), and the QR Scanner widget |
| `layers` | Three codes on top of each other, in cyan, magenta and yellow. Holds about **three times the text** in the same space | **Only the QR Scanner of apps made with this builder.** Phones cannot read it |

**QR Code** shows a fixed text, a field of the current record (`bindTable`, `bindColumn`) or the result of a query. `format` puts something around the value, for example `https://shop.example/item/{0}`. Also: `shape` (square, rounded, dots), `logo` in the middle, `caption` below, `level` of error correction. Users right-click it to copy or save the picture.

**QR Scanner** reads codes from the webcam and from pictures that are opened, dropped or pasted. It goes on after each code (`keepScanning`), counts a code that stays in view once, and turns the camera off while its form is hidden. The text can go into another widget or find the row in a Data Grid (`target`), into a field of the current record (`bindTable`, `bindColumn`), or to your code. Links are never opened by themselves. The webcam needs the main edition; the no-LLM edition reads pictures.

**From code** (every language; `qr` is a global like `app` and `db`):

```javascript
function scan1_scanned(text) {                       // also: scan1_failed(message)
    var row = db.query("SELECT * FROM Products WHERE SKU = ?", [text])[0];
    lblName.text = row ? row.Name : "Unknown code";
}
scan1.start(); scan1.stop(); scan1.load("photo.jpg"); // the scanner widget
var text = qr.scan();                                // a window with the scanner, "" = cancelled
qr.read("photo.jpg"); qr.readAll("many_codes.png");  // "" or [] with qr.lastError()
qr.save("https://example.com", "code.png", "color"); // "blackWhite", "color", "layers", or all settings:
qr.save(text, "code.pdf", { colorMode: "color", codeColor: "#0F766E", eyeColor: "#0F172A", shape: "dots", logo: "logo.png", size: 1200 });
qr1.text = "New text"; qr1.save("code.png");         // the QR Code widget
```

**Design with AI** knows both: *"add a color qr code"*, *"a qr scanner"*. `YourApp.exe --check-qr picture.png` prints what the reader finds in a picture.

## Sign-in and user accounts

Any app can require its users to sign in, in the main edition and in the no-LLM edition alike, in the designer's Run window and in the exported .exe.

| Sign-in screen of an exported app | A wrong password |
|---|---|
| ![Login](docs/screenshots/login_screen.png) | ![Wrong password](docs/screenshots/login_failed.png) |
| **Signed in: the user menu, only the forms this role may open** | **Administrators manage the users in the app** |
| ![Signed in](docs/screenshots/signed_in.png) | ![Users](docs/screenshots/users_admin.png) |

**Turning it on.** *Form → Add login screen* adds a *Login* form with a **Login Panel** (user name, hidden password with a hold-to-show eye button, Sign in), turns on *Require sign-in* and asks for the first administrator account. *File → Project settings → Sign-in* has the rest: the login form (or a built-in sign-in screen), the minimum password length, self sign-up on the login screen (new accounts get the role you choose, never `admin`) and automatic sign-out after a number of minutes without activity. If an app has no users yet, the login screen asks the first person to create the administrator account.

**Who can open what.** Until someone signs in, only the login form is shown: the other forms, the form tabs, the App menu (import, export, report) and the AI assistant are locked, and `app.showForm(...)` refuses. Each form has a **roles** property (for example `admin, manager`); empty means every signed-in user, and administrators can open every form. Tabs show only the forms the signed-in person may open. The *Account* menu has *Change password*, *Manage users* (administrators) and *Sign out*.

### Face and fingerprint sign-in (LLM edition)

| Face and Fingerprint buttons | Create an account |
|---|---|
| ![Sign in](docs/screenshots/login_screen.png) | ![Sign up](docs/screenshots/sign_up.png) |
| **Looking into the camera (the person here is a drawing)** | **Setting it up, after the password** |
| ![Face](docs/screenshots/face_sign_in.png) | ![Set up](docs/screenshots/face_fingerprint_setup.png) |

**Turning it on.** *Form → Add login screen* puts both buttons on the login form. On an existing Login Panel tick **faceSignIn** and **fingerprintSignIn**. *Design with AI* understands *"a login page with face recognition and fingerprint"*. To let people make their own account, tick *People may create their own account* in *Project settings → Sign-in*.

**Using it.** Create an account (or sign in once with the password), then set up a face or a finger; later this is under *Account → Face and fingerprint*, which asks for the password first. From then on one click on *Face* or *Fingerprint* signs in, without typing a user name. The password always keeps working.

| | Face | Fingerprint |
|---|---|---|
| Needs | Any webcam | A fingerprint reader set up in Windows (*Settings → Accounts → Sign-in options*), Windows 10 version 1903 or newer |
| How | The app finds the face, compares it with the accounts of this PC, and asks for a slow head turn to the left or right (chosen by chance), so a photo held in front of the camera does not get in | Windows Hello checks the finger and signs a random number with a key from the PC's security chip; the app checks the signature |
| What is kept | 5 × 128 numbers that describe the face, encrypted for the Windows user. No picture is ever saved | A public key. The app never sees a fingerprint |

**Good to know.**

* It is set up per PC and per Windows user, and is never part of an export: accounts travel with the exported app, faces and fingerprint keys do not.
* An ordinary webcam sees no depth. The head turn stops photos, but a video of the person turning the right way might get through. Treat face sign-in as a convenience, and leave it off for apps where that is not good enough.
* Windows Hello may also accept its own face recognition or the Windows PIN in place of the finger. That is decided by Windows, not by the app.
* A face can belong to one account only. Five unknown faces within five minutes pause face sign-in; disabled and locked accounts stay out. When an administrator resets a password, the face and fingerprint of that account are removed. *Users* shows who uses them and can remove them (*Face / finger*).
* The face model (`face.sgm`, 10 MB) goes into exported apps that have the Face button. In our test with 1,100 picture pairs of the same person and 1,100 of different people (Labeled Faces in the Wild), no two different people were taken for each other at the setting the app uses.
* `YourApp.exe --check-signin` lists what the PC has: face model, cameras, Windows Hello, fingerprint reader.

**Widgets** (palette category *Security*):

* **Login Panel**: the sign-in card; title, subtitle, button text, icon, accent colour, *remember the user name* (never the password). *faceSignIn* and *fingerprintSignIn* add the Face and Fingerprint buttons (LLM edition). Events `loginPanel_login(user, role)` and `loginPanel_failed(user, message)`.
* **User Manager**: for administrators: add users, reset passwords (optionally *must change at next sign-in*), change roles, disable, unlock, remove, and the sign-in history. Other users see a notice instead.
* **User Menu**: initials, name and role of the signed-in person, *Change password* and *Sign out*.
* A Button with the built-in action `signOut` or `changePassword`, and a Text Box with `password` on for a login form of your own.

**How passwords are kept.** Accounts live in the app's own database, in the internal table `_sgab_users`, which data views, exports and both AI assistants never show. A password is never stored: only `pbkdf2_sha256$600000$<salt>$<hash>`, with a random 16-byte salt from the operating system's secure random generator (`BCryptGenRandom` on Windows). The check takes constant time, a user name that does not exist costs as much time as a real one and gets the same message, and 5 wrong passwords lock the account for 30 seconds, then 1, 2, 4, 8 and at most 15 minutes. The implementation is checked against the RFC 4231 and RFC 7914 test vectors. Passwords are cleared from the boxes after every attempt, and the hashes never reach scripts. Good to know: sign-in protects the app; it does not encrypt the database file on disk, so keep the PC account itself protected if the data must stay secret from people who can open files on it.

**From code** (all seven languages; `auth` is a global like `app` and `db`):

```javascript
function app_login(user, role) {                  // also: app_logout(user)
    app.setStatus("Welcome " + auth.fullName);    // auth.user, auth.role, auth.isAdmin, auth.signedIn
    if (!auth.hasRole("manager")) btnDelete.enabled = false;
}
auth.login(name, password); auth.logout(); auth.changePassword(oldPassword, newPassword);
auth.addUser("sam", "Blue-river-7", "user", "Sam Lee"); auth.setRole("sam", "manager"); auth.setPassword("sam", "...", true);
auth.setActive("sam", false); auth.unlock("sam"); auth.removeUser("sam"); auth.users(); auth.history(50); auth.canOpen("Admin");
auth.loginWithFace(); auth.loginWithFingerprint();   // true, or false with auth.lastError()
auth.setUpSignIn(); auth.hasFace(); auth.hasFingerprint();
```

VBA: `Auth.User`, `Auth.HasRole("manager")`, `Sub App_Login(ByVal user, ByVal role)`; Python: `auth.user`, `auth.login(name, password)`. Accounts can also be added from the command line: `SuperGUIAppBuilder --add-user app.sgab sam Blue-river-7 user "Sam Lee"`.

**Design with AI** understands it too: *"a login page"*, *"sign in screen with a logout button"* (typos included) builds a login form and turns sign-in on.

**The full example with sign-in.** `examples/sales_manager_secure.sgab` (made by `tools/make_secure_example.py`) is the Sales Manager behind a login screen, with a *Users* form for administrators and sign-up, Face and Fingerprint buttons, and three demo accounts: `admin` / `Admin-2024!` (administrator), `demo` / `Demo-2024!` (user: no *Sheets*, no *Users*) and `viewer` / `Viewer-2024!` (viewer: no record editor either). Both editions' releases have it as one .exe. An exported app that requires sign-in also needs it on the command line: `--login <user> <password>` before `--screenshot` or `--ai-ask`.

---

## Works fully offline

Nothing in the builder or in exported apps uses the network:

* Excel files are parsed and written by built-in code (ZIP + Office Open XML), with no Excel, COM or online service involved.
* Data is stored in a local SQLite file (the Qt SQLite driver is built in).
* JavaScript, VBA, C#, Java, C++ and R modules run in the embedded engine (`QJSEngine`). R does not have to be installed.
* Python modules run in the **local** Python 3. The builder looks for `SGAB_PYTHON`, then a `python` folder next to the program (a portable Python you can ship with the app), then `python3`/`python` on PATH. No packages need to be downloaded; you can import any package that is already installed.
* Help, the scripting reference, the code blocks and the example project are all built in.
* The **AI data assistant** runs a small language model on the PC itself (see below). It never uses the internet.

---

## Offline AI data assistant

Ask questions about the imported Excel data in plain words, spelling mistakes included: *"totl amout by regoin"*, *"whcih prodcut sold the most units in the est?"*, *"analyse the sales tabel and give recomendations"*. The assistant is in the builder (**AI Assistant** tab, Ctrl+3) and in exported apps, as the **AI Assistant widget** placed on a form (see below) or in the menu bar (Ctrl+Shift+A).

![AI assistant](docs/screenshots/ai_assistant.png)

### Suggested actions: no typing needed

Users of an app often do not know what to ask. The assistant looks at the data first and offers **ready-made analyses as buttons** (and as links in the chat), so the user just picks one:

| Action | What it gives |
|---|---|
| **Analysis report** | Overview (rows, date range, totals), best and worst per group, best and weakest month, red flags and the top recommendations. *Open as a printable report* turns it into a report window (print, PDF, HTML). |
| **Find red flags** | Everything that looks wrong or risky, most serious first: rows below target, bad statuses, a drop in the last month, a group far below the average, one group carrying most of the total, duplicates, missing values, names written in different ways ('East' / 'east '), numbers stored as text, negative values, unusual values, dates in the future or not valid. Each one is marked **Critical**, **Warning** or **Info** with what to do about it. |
| **Critical issues** | Only the critical red flags (or, when there are none, the warnings worth checking). |
| **Recommendations** | What to do next, most important first, from the red flags plus the best and weakest performer and the best month. |
| **Top / Bottom performers** | Ranking of the people (sales reps, employees), customers or products by the main number column, with share of total, rows and average. |
| **Trends** | The main number per month: best and weakest month, first vs last month, first half vs second half, and any sudden drop. |
| **Issues in &lt;column&gt;** | The problems of one column and the rows behind them (offered for the columns that have problems). |

Every finding is **computed with SQL queries and the analyzer**, so the actions also work on PCs without the AI pack. When the model is available it adds a two- or three-sentence summary at the top, and every number in that summary is checked against the findings (a summary with an invented number is dropped). After each result the assistant suggests what to look at next. Typed requests that mean an action (*"find red flags"*, *"any critcal isues?"*, *"who are the top performers"*, *"problems in regoin"*) run the same action.

![AI Assistant widget](docs/screenshots/ai_widget_report.png)

### The AI Assistant widget: you decide which apps have it

**AI Assistant** is a widget in the designer's *Data* palette. Drop it on any form (or ask the AI designer: *"add an AI assistant"*) and the exported app gets the assistant there, as a normal part of the app's design. Its settings: `title`, `dataTables` (the tables it may use; empty = the tables the app's forms and scripts use) and `showResultTable`. It only sees the app's own data range, so an app about customers is never answered from other tables of the database. Exporting a project that has the widget includes the AI pack automatically. Apps without the widget can still offer the assistant from the menu bar (*Project settings > Add an "AI Assistant" menu*). The example app has it on its *AI insights* tab.

### Only its own field

Both AIs refuse anything outside their job, before the model is even asked: news, weather, politics, sports, celebrities, social media, jokes, poems, recipes, crypto prices, translation, homework, chit-chat. The data assistant answers only about the app's data; the AI designer only designs the app's forms. A word that the data itself uses (a "Weather" column) is allowed.

How it works:

1. **Spelling is fixed first.** Misspelled table, column and value names are matched to the real names in the data (`regoin` becomes Region, `est` becomes East, `eletronics` becomes Electronics). The answer shows what was understood and what was fixed.
2. **The model writes one query.** A small local model (`sgab-analyst`, trained for this job, see below; or a general Qwen3.5 model, run by llama.cpp's `llama-server` on 127.0.0.1) gets a description of the tables, columns, value lists and ranges. Its reply is forced into JSON: a SQL query, an analysis request, or a refusal.
3. **The app runs the query itself.** Only one read-only `SELECT` is accepted, wrapped so nothing can change the data. Unknown names are fixed or sent back to the model with the error, up to 3 tries.
4. **Every number is checked.** The model only words the answer. Every number in its text must appear in the query result. If one does not, the real result is shown instead. The rows behind the answer and the SQL are always shown.
5. **Only data questions are answered.** General questions ("write a poem", "who won the world cup") are refused. Questions the data cannot answer ("profit margin" without a cost column) and questions with no matching rows get a clear alert. Analysis questions use the built-in analyzer's findings and recommendations.

### Two small models trained for this app

Instead of one general model for everything, the app ships **two small models, each trained for one job**: `sgab-designer` designs forms (and their code, which stays in sync with the design) and `sgab-analyst` answers questions about the data. Both are Qwen3-0.6B fine-tuned on this app's own prompts (LoRA, `tools/train_models`), stored as 640 MB GGUF files that llama.cpp runs offline. They are used for their job whenever they are in `ai\models`; *AI settings > Use the models trained for this app* switches back to the general models.

The training data is made by the app itself (`--ai-dataset`), so the prompts are exactly the ones it sends at run time: 30 made-up business databases (shops, clinics, gyms, ...), misspelled requests, off-topic and unanswerable questions, new forms and changes to existing forms. The tests below use **4 other databases the models never saw** (bakery, vet clinic, cinema, bike share), on a 4-thread CPU with no GPU:

| Held-out test | Trained models (0.6B, 2 × 640 MB) | General Qwen3.5-2B (1.28 GB) |
|---|---|---|
| 80 questions about the data: right answer | **71 / 80** (89%) | 54 / 80 (68%) |
| Time per question | **3.2 s** | 15.0 s |
| 40 forms (20 new, 20 changes): exactly what was asked | **29 / 40** (F1 0.91) | 3 / 40 (F1 0.38) |
| Time per form | **5.6 s** | 59.6 s |
| `tests/ai_eval.py` (27 questions on the example data) | 27 / 27 in **84 s** | 27 / 27 in 301 s |
| `tests/ai_design_eval.py` (8 design requests) | 8 / 8, 3 to 26 s each | 8 / 8, 21 to 51 s each |

The held-out tests are written in the same style as the training data, so they favour the trained models somewhat; the last two rows are the repository's own hand-written tests.

![AI designer with the trained model](docs/screenshots/ai_trained_designer.png)

![AI data assistant with the trained model](docs/screenshots/ai_trained_assistant.png)

**Training them again** (CPU only is fine, about 2 to 3 hours per model):

```
python3 tools/train_models/make_data.py --app build/SuperGUIAppBuilder --out data      # training + test data, made by the app
python3 tools/train_models/train.py --base <Qwen3-0.6B folder> --data data/designer_train.jsonl --eval data/designer_eval.jsonl --out models/designer --epochs 1
python3 tools/train_models/export.py --merged models/designer/merged --role designer --llama-src <llama.cpp source> --quantize <llama-quantize> --out gguf
python3 tools/train_models/evaluate.py --app build/SuperGUIAppBuilder --data data --ai <ai folder> --label trained --out eval/trained.json
```

(the same with `analyst`). `evaluate.py --general` runs the same tests on the general model.

**Hardware.** The assistant is optional. At start it checks the PC's memory, CPU threads and AVX2, and picks the strongest model the PC runs well: the two trained models (in the Windows zip) need about 2 GB of RAM each, the 2B model about 4 GB of RAM, the 4B model about 7 GB and 6 CPU threads, the 9B model about 14 GB (a 16 GB PC) and 8 threads; 4B and 9B also need AVX2. PCs that are too weak get a one-time alert, and the rest of the app works normally without the AI. Old CPUs, few threads or little RAM give a "may be slow" note. *AI settings > Model* shows every model found, marks the one chosen for this PC, and can pin another one or turn the assistant off.

**The AI pack.** The engine and models are an `ai` folder next to the program: `llama-server` with its libraries, and `models/*.gguf`. Everything is stored in this repository's [`ai-pack` release](https://github.com/monster7140/superappbuilder/releases/tag/ai-pack): llama-server for Windows and Linux, the portable Python, and the two trained models (`sgab-designer`, `sgab-analyst`) and the Qwen3.5 2B, 4B and 9B models (Apache 2.0; llama.cpp is MIT, so both may be shipped with your apps). GitHub allows at most 2 GB per release file, so the 4B and 9B models are stored in parts (`Qwen3.5-9B-Q4_K_M-00001-of-00004.gguf`, ...). Put all parts of a model in `ai\models`: the app counts them as one model and the engine loads them together; a model with a missing part is not used and the AI panel says which part is missing.

* **Stronger AI on a good PC:** download the 4B or 9B files from the release into `ai\models` next to SuperGUIAppBuilder.exe. Nothing else to set: the app switches to the best model the PC can run.
* **Build with no internet:** copy the release files once (USB stick) into a folder, then `python tools/fetch_ai_pack.py --platform win --out dist/ai --python dist/python --models 2B,4B --files <that folder> --offline` builds the `ai` folder from it. Without `--offline` missing files are downloaded from the release (github.com only) and kept in `--files` for next time.
* `tools/mirror_ai_pack.py` (the *ai-pack* workflow) filled the release once from llama.cpp and Hugging Face, with SHA-256 checks for every file; normal builds never contact those sites.

The folder is also found in `SGAB_AI_DIR` and in `%LOCALAPPDATA%\SuperGUIAppBuilder\ai`, where one shared copy serves every app. *Export app as executable* copies the engine and the trained `sgab-analyst` model (or, without it, the smallest general model and the one this PC uses) into a hidden `ai` folder next to the exported program (`--with-ai` on the command line). Copy that folder along with the .exe.

---

## Language support

| Language | How it runs | Supported |
|---|---|---|
| **JavaScript** | Natively in `QJSEngine` | Everything: ES5 on Qt 5.7 to 5.11, and newer syntax (arrow functions, `let`, template literals) on Qt 5.12 or newer. |
| **Python** | Local Python 3 process, JSON-lines bridge | Everything in Python, including the standard library and installed packages. Calls to `app`, `db`, `excel`, `analysis`, `report` and widgets are forwarded to the app. Needs Python 3 on the PC (or a bundled `python` folder). |
| **VBA** | Translated to JavaScript (line numbers kept) | `Sub`/`Function`, `Dim`/`ReDim`/`Const`, `If…ElseIf…Else`, single-line `If`, `For`/`For Each`/`Do…Loop`/`While…Wend`, `Select Case` (lists, ranges, `Is`), `With`, `Exit`, `MsgBox`, `InputBox`, `Debug.Print`, string, date, conversion and `Format` functions, `Collection`, `Scripting.Dictionary`, arrays, and the Excel sheet model (`Worksheets`, `Range`, `Cells`, `ActiveSheet`, `End(xlUp)`, `Offset`, `Application.Run`). Formatting (`Font`, `Interior`) is accepted and ignored. |
| **C#** | Translated to JavaScript | Methods (class wrappers are flattened), typed and `var` variables, `foreach`, `for`, `while`, `switch`, `try/catch/finally`, string interpolation `$"..."`, `string.Format` with `{0:N2}`-style formats, `List<T>`, `Dictionary<K,V>`, arrays, `Console.WriteLine`, `MessageBox.Show`, `Math`, `Convert`. |
| **Java** | Translated to JavaScript | Static or instance methods, enhanced `for`, `ArrayList`, `HashMap`, `String.format`, `System.out.println`, `Integer`/`Double` parsing, `Collections.sort`, `JOptionPane`, casts. |
| **C++** | Translated to JavaScript | Functions, `auto`, range-for, `std::vector`, `std::map`, `std::string`, `std::cout`/`printf`, `std::to_string`, `static_cast`, `->` member access on widgets. |

| **R** | Translated to JavaScript, no R installation | Functions with default and named arguments, `if`/`for`/`while`/`repeat`/`switch`, vectors with names and calculations on whole vectors, lists, data frames (`df$col`, `df[rows, cols]`, `subset`, `merge`, `aggregate`, `order`, `rbind`, `summary`), `sapply`/`lapply`/`tapply`/`Reduce`/`do.call`, `paste`/`sprintf`/`format`/`gsub`/`regmatches`, `Date` values, statistics (`mean`, `sd`, `quantile`, `cor`...), `tryCatch`, `<<-` and closures. Members with `$`: `db$query(sql)`, `lblTotal$text <- "..."`; `as.data.frame(db$query(sql))` gives a data frame. |

**Limitations.** VBA has `On Error GoTo label`, `On Error Resume Next`, `On Error GoTo 0` and `Err`; `Resume`, `GoTo` and `GoSub` are not supported. An error that is not handled is reported in the Output window and stops the handler. R has no packages (`library`), plots, matrices, `apply` or models such as `lm`; the editor names the line and what to use instead. VBA, C#, Java and C++ are translated scripting subsets, not full compilers. User-defined classes or structs (other than the wrapper class whose methods become functions), generics and templates of your own, pointers, LINQ and lambdas in those four languages are **not** supported. Use JavaScript or Python for code that needs them. Legacy `.xls` (BIFF) files are not supported: save them as `.xlsx` or `.csv`. Formulas are imported as their last calculated values. Writing a formula into a cell from a macro stores the text; use custom sheets for calculated columns.

---

## Quick start

1. **Import Excel** (Ctrl+I): pick workbooks, tick the sheets, check the detected header row in the preview, and choose the table names.
2. **Design**: drag widgets onto the form. For example, set a Data Grid's `bindTable` to `Sales`, a KPI Card's `bindQuery` to `SELECT SUM(Amount) FROM Sales`, and a Chart's query to `SELECT Region, SUM(Amount) FROM Sales GROUP BY Region`.
3. **Code**: double-click a button to create its handler, or use *Code blocks*.
4. **Run** (F5), then **Check** (Ctrl+Shift+B) if something is wrong.
5. **Export** (Ctrl+E) to get a stand-alone program.

Open **File → Open example → sales_manager.sgab** to explore a complete app. It has five forms (dashboard, record editor, reports, sheets and macros, and AI insights with the AI Assistant widget) and modules in all seven languages. The buttons are named by what they do; hover over one to see which module and language runs it.

### The same handler in each language

```javascript
// JavaScript
function cboRegion_changed(value) {
    grid1.setFilter(value === "(All)" ? "" : "Region = '" + value + "'");
    lblTotal.text = "Total: " + db.scalar("SELECT SUM(Amount) FROM Sales WHERE Region = ?", [value]);
}
```
```python
# Python
def cboRegion_changed(value):
    grid1.setFilter('' if value == '(All)' else "Region = '%s'" % value)
    lblTotal.text = 'Total: %s' % db.scalar('SELECT SUM(Amount) FROM Sales WHERE Region = ?', [value])
```
```vb
' VBA
Sub cboRegion_Change(ByVal value)
    If value = "(All)" Then grid1.SetFilter "" Else grid1.SetFilter "Region = '" & value & "'"
    lblTotal.Text = "Total: " & Format(db.Scalar("SELECT SUM(Amount) FROM Sales WHERE Region = ?", Array(value)), "#,##0.00")
End Sub
```
```csharp
// C#
void cboRegion_Changed(string value) {
    grid1.SetFilter(value == "(All)" ? "" : $"Region = '{value}'");
    lblTotal.Text = string.Format("Total: {0:N2}", db.Scalar("SELECT SUM(Amount) FROM Sales WHERE Region = ?", new List<object> { value }));
}
```
```java
// Java
void cboRegion_changed(String value) {
    grid1.setFilter(value.equals("(All)") ? "" : "Region = '" + value + "'");
    lblTotal.setText(String.format("Total: %.2f", db.scalar("SELECT SUM(Amount) FROM Sales")));
}
```
```cpp
// C++
void cboRegion_changed(std::string value) {
    grid1->setFilter(value == "(All)" ? "" : "Region = '" + value + "'");
    lblTotal->setText("Total: " + std::to_string(db.scalar("SELECT SUM(Amount) FROM Sales")));
}
```

```r
# R
cboRegion_changed <- function(value) {
    grid1$setFilter(if (value == "(All)") "" else paste0("Region = '", value, "'"))
    total <- db$scalar("SELECT SUM(Amount) FROM Sales WHERE Region = ?", list(value))
    lblTotal$text <- paste("Total:", format(total, nsmall = 2, big.mark = ","))
}
```

Handler names are `<widget>_<event>`. The events are `clicked`, `changed`, `entered`, `selected`, `edited`, `moved`, `imported`, `exported` and `timeout`, plus `<Form>_load` and `app_start`. VB and .NET style names such as `btnSave_Click` and `cbo_Change` are accepted too.

---

## Building

Requirements: Qt **5.7 to 5.15** (modules Core, Gui, Widgets, Sql, Qml and PrintSupport; Test for the tests), CMake 3.5 or newer, and a C++11 compiler (MSVC 2015 or newer, MinGW, GCC or Clang). Python 3 is optional; it is only needed for Python modules.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd build && ctest --output-on-failure      # on Linux without a display, set QT_QPA_PLATFORM=offscreen
```

You can also open `CMakeLists.txt` in Qt Creator and build there.

**qmake (.pro), offline, for example Qt 5.9 with MinGW.** No CMake needed: open **`superappbuilder.pro`** in Qt Creator (*File → Open File or Project*), pick your kit (for example *Desktop Qt 5.9 MinGW 32bit*), then *Build* (Ctrl+B) and *Run* (Ctrl+R). The no-LLM edition is **`no-llm-edition/no-llm-edition.pro`**. Nothing is downloaded: the build needs only Qt and the compiler of its kit. The programs end up in the `bin` folder of the build folder (Qt Creator puts the build folder next to the source folder); `SuperGUIAppBuilder` is the one to run, and `sgab_player` and `sgab_launcher` are built next to it. From the command line (the Qt kit's own prompt): `qmake superappbuilder.pro`, then `mingw32-make -j4` (MinGW), `nmake` (MSVC) or `make`; `mingw32-make check` runs the tests. `CONFIG+=sgab_no_tests` on the qmake line skips the test programs for a faster build. The qmake files are in `qmake/` and build exactly the same programs as `CMakeLists.txt`.

The build produces:

* `SuperGUIAppBuilder`: the builder (IDE).
* `sgab_player`: the runtime that exported apps are built from. It must stay next to the builder.
* `sgab_launcher`: the start-up part of a single-file app (plain C++, no Qt). It must stay next to the builder.
* `sgab_tests`, `sgab_auth_tests`, `sgab_windows_tests`, `sgab_table_tests`, `sgab_ide_tests`, `sgab_ai_tests` and `sgab_aidesigner_tests`: the test suites.

**Windows deployment.** Run `windeployqt SuperGUIAppBuilder.exe` and `windeployqt sgab_player.exe` in the output folder. Then *Export app as executable* packs the Qt runtime from that folder into each exported .exe (or copies it next to the app with `--folder`), so the exported app runs on any Windows PC with no installation and no internet. `sgab_launcher.exe` (the small start-up part of a single-file app, built with the static C runtime so it needs no DLL) must also stay next to the builder. CI builds this folder for you with Qt 5.9: download `SuperGUIAppBuilder-Qt5.9-windows-x64.zip` from the [windows-latest release](https://github.com/Monster7140/superAPPbuilder/releases/tag/windows-latest). It includes the Qt and Visual C++ runtimes and a portable Python, so it runs offline with no installation.

**32-bit and 64-bit Windows, MinGW or MSVC.** Every Windows kit works: MinGW 32-bit (the kit of the Qt 5.9 installer), MinGW 64-bit (Qt 5.12 or newer; Qt 5.9 has no 64-bit MinGW kit), MSVC 32-bit and MSVC 64-bit. In Qt Creator pick the kit and build; on the command line use the Qt kit's own prompt (for MinGW, *Qt 5.9 for Desktop (MinGW 5.3.0 32 bit)*) and `cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release`, then `cmake --build build`. Run `windeployqt` from the same prompt: with MinGW it also copies the MinGW runtime (`libgcc_s_dw2-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`). `sgab_launcher` is linked with `-static` on MinGW (like `/MT` on MSVC), so single-file apps still need no DLL.

* A **32-bit build runs on 32-bit and 64-bit Windows**, and the apps it exports are 32-bit as well. Build with a 32-bit kit when your apps must also run on 32-bit PCs. A 64-bit build (and the apps it exports) needs 64-bit Windows. 32-bit programs are built *large address aware*, so on 64-bit Windows they can use up to 4 GB.
* The **AI engine** (`llama-server`) and the **portable Python** in the AI pack are 64-bit programs. They also work with a 32-bit builder on 64-bit Windows (they run as their own processes). On 32-bit Windows the app recognises them as 64-bit programs and does not try to start them: the AI panel says that the language model needs 64-bit Windows, the ready-made analyses and the built-in app designer keep working, and Python modules use a 32-bit Python from PATH (or `SGAB_PYTHON`). `SGAB_FAKE_OS_ARCH=i386` simulates 32-bit Windows for testing.
* CI builds and tests all four kinds; the 32-bit MinGW build (Qt 5.9) is also packaged, exported and run on a clean PC, and published as `SuperGUIAppBuilder-windows-x86.zip` in the [windows-latest release](https://github.com/monster7140/superappbuilder/releases/tag/windows-latest).

### Step by step: build offline on Windows with Qt Creator (Qt 5.9, MinGW 32-bit)

This is the build that needs nothing but the Qt installer: no CMake, no internet, no other downloads. It also works with any other Qt 5.7 to 5.15 kit (see the notes after the steps).

**What you need, copied once to the offline PC (for example on a USB stick):**

| File | Where to get it | Used for |
|---|---|---|
| `qt-opensource-windows-x86-5.9.9.exe` (about 2.4 GB) | Qt archive: `download.qt.io/archive/qt/5.9/5.9.9/` | Qt 5.9, the MinGW 5.3 compiler and Qt Creator, all in one installer |
| The source code | *Code > Download ZIP* on this repository, or `source/` in the [full-offline release](https://github.com/monster7140/superappbuilder/releases/tag/full-offline) | what you build |
| `SuperGUIAppBuilder-Qt5.9-windows-x64.zip` (optional) | [windows-latest release](https://github.com/monster7140/superappbuilder/releases/download/windows-latest/SuperGUIAppBuilder-Qt5.9-windows-x64.zip) | its `ai` folder (AI engine + the two trained models) and its `python` folder (portable Python) |
| More models (optional) | [ai-pack release](https://github.com/monster7140/superappbuilder/releases/tag/ai-pack): `sgab-designer-...gguf`, `sgab-analyst-...gguf`, `Qwen3.5-2B/4B/9B-...gguf` | stronger or general AI models |

**1. Install Qt 5.9.9 (offline).**
1. Run `qt-opensource-windows-x86-5.9.9.exe`. If it asks for a Qt account, unplug the network (or turn Wi-Fi off) and start it again: offline, the installer skips the account page.
2. Install folder: keep `C:\Qt\Qt5.9.9` (a short path with no spaces avoids MinGW trouble).
3. On *Select Components* tick **Qt 5.9.9 > MinGW 5.3.0 32 bit** and **Tools > MinGW 5.3.0**. Qt Creator is always installed. Nothing else is needed (the app uses Core, Gui, Widgets, Sql, Qml, Multimedia, PrintSupport and Test, all part of that kit).
4. Finish. Start menu now has *Qt Creator* and the prompt *Qt 5.9.9 for Desktop (MinGW 5.3.0 32 bit)*.

**2. Put the source in a short folder,** for example unzip it to `C:\src\superappbuilder` (no spaces, no accents in the path).

**3. Open the project in Qt Creator.**
1. *File > Open File or Project...* and pick **`C:\src\superappbuilder\superappbuilder.pro`** (the main edition, with the offline language model). The no-LLM edition is **`no-llm-edition\no-llm-edition.pro`**.
2. On *Configure Project* tick the kit **Desktop Qt 5.9.9 MinGW 32bit** and click *Configure Project*. If the kit shows a red or yellow mark, open *Tools > Options > Kits* and check that its compiler is *MinGW 5.3.0 32bit* and its Qt version is *Qt 5.9.9 MinGW 32bit*.
3. Bottom-left, set the build type to **Release** (the computer icon above the green Run arrow).

**4. Build.** *Build > Build All* (Ctrl+Shift+B). The first build takes a few minutes. The programs are in the build folder Qt Creator made next to the source, in `bin`, for example `C:\src\build-superappbuilder-Desktop_Qt_5_9_9_MinGW_32bit-Release\bin`: `SuperGUIAppBuilder.exe` (the builder), `sgab_player.exe` (the runtime of exported apps), `sgab_launcher.exe` (the start-up part of single-file apps) and `face.sgm` (the face model for face sign-in, LLM edition). Keep them together.

**5. Run the tests (optional).** In the *Qt 5.9.9 for Desktop (MinGW 5.3.0 32 bit)* prompt: `cd` to the build folder and run `mingw32-make check`. Every suite must print `0 failed`. To build faster without tests, add `CONFIG+=sgab_no_tests` under *Projects > Build > qmake > Additional arguments*.

**6. Run it.** Ctrl+R in Qt Creator starts `SuperGUIAppBuilder`. Open `examples\sales_manager.sgab` from the source folder to try it.

**7. Make the `bin` folder run anywhere (deploy).** In the *Qt 5.9.9 for Desktop (MinGW 5.3.0 32 bit)* prompt:
```
cd C:\src\build-superappbuilder-Desktop_Qt_5_9_9_MinGW_32bit-Release\bin
windeployqt --release --no-translations SuperGUIAppBuilder.exe
windeployqt --release --no-translations sgab_player.exe
```
This copies the Qt DLLs, the plugins (`platforms`, `sqldrivers`, ...) and the MinGW runtime (`libgcc_s_dw2-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`) next to the programs. Now `SuperGUIAppBuilder.exe` starts by double-click, and *Export app as executable* can pack this runtime into the apps it exports.

**8. Add the offline AI (main edition).** Copy the **`ai`** folder from `SuperGUIAppBuilder-Qt5.9-windows-x64.zip` into the `bin` folder, so you have `bin\ai\llama-server.exe` and `bin\ai\models\sgab-designer-...gguf`, `sgab-analyst-...gguf`. That is all: the AI panel shows *AI ready: sgab-analyst...* and *Design with AI* uses `sgab-designer`. Model files you download from the [ai-pack release](https://github.com/monster7140/superappbuilder/releases/tag/ai-pack) go into `bin\ai\models` too (all parts of a split model). Without the zip, `python tools\fetch_ai_pack.py --platform win --out bin\ai --models designer,analyst --files <folder with the release files> --offline` builds the same folder from release files you copied. The no-LLM edition needs no `ai` folder.

**9. Python modules (optional).** Copy the **`python`** folder from the same zip into `bin` (a portable Python 3.11), or install Python 3 on the PC. Without it everything else works; only modules written in Python need it.

**10. Export an app.** In the builder: *Export .exe*, or from the prompt `SuperGUIAppBuilder.exe --export-exe examples\sales_manager.sgab C:\out\SalesManager.exe` (add `--with-ai` to copy the AI next to it). The exported .exe runs on any Windows PC with no installation. Apps exported by a 32-bit build are 32-bit and also run on 32-bit Windows.

**Other kits.**
* **MinGW 64-bit** needs Qt 5.12 or newer (Qt 5.9 has no 64-bit MinGW kit): install *Qt 5.12.x > MinGW 7.3.0 64-bit* and *Tools > MinGW 7.3.0 64-bit*, pick that kit in step 3, and run `windeployqt` from that kit's prompt.
* **MSVC (32 or 64-bit)**: install Visual Studio 2015 or newer (or its Build Tools) with *Desktop development with C++*, and the Qt kit *msvc2015* / *msvc2015_64* (or *msvc2017_64* in Qt 5.12+). Build in Qt Creator the same way; on the command line use `nmake` instead of `mingw32-make`. On a PC without Visual Studio the exported apps also need the Visual C++ runtime DLLs next to them: `windeployqt --compiler-runtime` copies them.
* **CMake** builds the same programs (`CMakeLists.txt`); see above.

**Common problems.**

| Message | Fix |
|---|---|
| `undefined reference to ApiCatalog::...` or `Snippets::plainBody` | Old `qmake\ide\ide.pro`: take the current source (it lists `snippetlibrary.cpp` and `apicatalog.cpp`). Then *Build > Run qmake* and *Rebuild All*. |
| `cannot find -lsgab_core` (or `-lsgab_ide`) | A part was built in another configuration. *Build > Clean All*, *Build > Run qmake*, then *Build All* again. |
| `mingw32-make: *** ... Error 2` with a path that has spaces or accents | Move the source and the build folder to a short plain path such as `C:\src`. |
| *The program can't start because Qt5Core.dll (or libgcc_s_dw2-1.dll) is missing* | Run step 7 (`windeployqt`) from the kit's own prompt, not from a plain cmd. |
| *This application failed to start because it could not find or load the Qt platform plugin "windows"* | Same: `windeployqt` adds the `platforms` folder. |
| Qt Creator says the kit has no compiler, or `g++` is not found | *Tools > Options > Kits*: pick *MinGW 5.3.0 32bit* as the C and C++ compiler of the kit (it is in `C:\Qt\Qt5.9.9\Tools\mingw530_32\bin`). |
| AI panel: *The AI pack is not installed: the AI engine (llama-server) was not found* | The `ai` folder is not next to `SuperGUIAppBuilder.exe`. Check `bin\ai\llama-server.exe` exists. `SGAB_AI_DIR` can point to another folder. |
| AI panel: *This PC runs 32-bit Windows, and the AI engine ... is a 64-bit program* | The engine is a 64-bit program, so it cannot run on 32-bit Windows. Everything else works there (ready-made analyses, the built-in designer), or use the no-LLM edition. |
| AI panel: *No AI model for this job is installed* | Copy the matching `sgab-designer-...gguf` / `sgab-analyst-...gguf` from the ai-pack release into `bin\ai\models`. |
| Antivirus blocks `llama-server.exe` | Allow it. It only listens on 127.0.0.1 and never goes on the internet. |

### Command line

```
SuperGUIAppBuilder [project.sgab]                         open the designer
SuperGUIAppBuilder --run project.sgab                     run an app without the designer
SuperGUIAppBuilder --import-excel book.xlsx data.db       import every sheet into SQLite (add --append to append)
SuperGUIAppBuilder --build-sheet data.db sheet.json       build a custom sheet from a JSON definition
SuperGUIAppBuilder --export-exe project.sgab out.exe [--folder]
                                                         export a stand-alone app as one .exe (or a folder)
SuperGUIAppBuilder --add-user app.sgab user password [role] [full name]
                                                         add a sign-in account (stored as a salted PBKDF2 hash)
SuperGUIAppBuilder --screenshots dir [project.sgab]       save documentation screenshots
SuperGUIAppBuilder --ai-ask project.sgab "question" ...   check the AI assistant on this PC and answer questions (JSON lines)
<exported app> --reset-data | --data-path | --screenshot file.png [--ai-question "..."] | --ai-ask "question" ...
               [--login user password]                   sign in first (apps that require sign-in)
```

---

## Tests

`ctest` runs eight suites: core tests; the window tests (`sgab_windows_tests`: pages, windows, dialogs, the page history and the shared navigation, with real dialogs in all seven languages); the QR code tests (`sgab_qr_tests`: every kind, color and shape made and read back, also turned, tilted, in shadow and noisy like a camera picture, several codes in one picture, damaged codes, the widgets with a stand-in camera, data binding, and the `qr` object in every language); the table tests (`sgab_table_tests`, see below); the sign-in tests (`sgab_auth_tests`: SHA-256, HMAC and PBKDF2 against the RFC test vectors, salts, tampered hashes, password rules, lockout and unlock, disabled accounts, the last administrator, no password anywhere in the database file, locked forms and roles, the Login Panel, first administrator and sign-up, the script API in all seven languages, Design with AI making a login form); designer and export tests that drive the real main window with simulated mouse and keyboard input (including switching between light and dark mode, and the code editor); AI assistant tests; and AI app designer tests.

* **Core**: ZIP inflate and deflate, reading an `.xlsx` written by openpyxl, xlsx write/read round trip, cell references, CSV, numeric text parsing, header detection on sheets with title rows, dynamic import with type inference, append mode with new columns, export back to the source workbook layout, analyzer findings (outliers, missing values, inconsistent spelling), report building, chart rendering, project save/load, the exe payload, creation of all 62 widget types, **code building the UI in all seven languages** (create, change, move, remove widgets, new widgets firing their handlers), the layout-code round trip, the Spreadsheet widget with several files and tabs (JavaScript, VBA, Python), Pivot Table, Tree View, Gauge and the other new widgets bound to data, custom sheets built from several tables with joins and formulas (JavaScript, VBA, Python) and rebuilt after data changes, VBA macros on Spreadsheet tabs and custom sheets (run from a button and from code), irregular sheet import (range, two-row header, merged cells, notes below the table) and combining tabs from two files, data-binding synchronization (grid ↔ fields ↔ KPI), and one test per language (JavaScript, VBA, C#, Java, C++, R and Python, each controlling widgets and the database). **Code conversion**: the whole example app converted to each of the seven languages runs with exactly the same checks; every module goes through all 42 language pairs in a row (336 conversions, each result valid code of its language) and still behaves the same; common constructs (loops, if/else, switch, try/catch, functions with return values) run correctly after converting to each language; Python-only code is kept as TODO comments. **R**: a script that uses the main functions prints exactly what the R program prints (`tests/data/r`). It also covers the Excel and report API from scripts, handler naming, the runtime helpers, the built-in Import, Export and Report buttons, **the whole example app run headless in all seven languages**, and the seven code samples in this README.
* **Tables** (`sgab_table_tests`): formulas checked against expected results, references that move when cells are copied and rows are inserted, circular references, number formats, formulas and styles written to and read from `.xlsx`, typing in the spreadsheet, undo and redo, grid filters, sorting on several columns, totals, calculated columns, input checks, paste and fill, colour rules, remembered layouts, the script calls in JavaScript and VBA, making and changing tables, and a table of 50,000 rows.
* **Designer**: adding a widget, moving and resizing it with the mouse, keyboard nudging, undo and redo, rubber-band selection, align, copy and paste with unique names, renaming a widget (its handlers are renamed in the code too), property edits, Check, then Run and clicking the button, saving and reopening a project, opening the example in the designer, two-way layout code (designer edits rewrite the code; code with loops creates, moves and deletes widgets; errors leave the form unchanged; undo; pending code applied before Run), the custom-sheet dialog plus a VBA macro run from the designer, switching a module's language in the language box (converted at once, Ctrl+Z goes back, unreadable code left unchanged, and the converted Python macro run in the app), and the single-file .exe (every file unpacked byte for byte, arguments passed on, the cache reused, damaged files refused, and the exported example started from it), and the **code editor**: every snippet of every language translated and parsed (Python with Python's own parser), the API catalog against the real API classes, suggestions after `db.` and widget names in all seven languages, nothing suggested inside strings and comments, snippet fields with Tab, Shift+Tab and mirrored fields, prefix + Tab, auto-closing pairs, comment toggling in each comment style, moving, copying and deleting lines, find and replace, folding, and the snippet explorer.

A third suite tests the **AI assistant** without a model. It uses a stand-in for `llama-server` (`tests/data/mock_llama_server.py`) and covers: spelling fixes, refusing off-topic questions, rejecting SQL that would change data, fixing misspelled values and names in the model's SQL, retrying after an SQL error, the "no matching rows" alert, analysis answers, replacing an answer that invents a number, choosing a model for each hardware tier, and the panel itself. CI also checks the **real model**. `tests/ai_eval.py` asks 15 questions, most with typos, and compares the answers with values computed directly in SQL. The report is uploaded with the screenshots. On Windows the exported app with its `ai` folder is also run on a simulated clean PC.

* **AI app designer** (`sgab_aidesigner_tests`): name matching with typos, reading model answers (code fences, comments, trailing commas, answers cut off), repairing a spec full of wrong table, column, widget, property and event names, unsafe SQL and broken code (none of it reaches the app), unique names across the project, the built-in planner on misspelled requests (data entry, dashboard, list with search and filter, record editor, calculated total), refinement by chat and undo, the generated code run in the app (required check, saving, clearing), conversion of the generated code to all seven languages, changing a hand-made form without moving its widgets, the model path against a mock llama-server (the JSON schema and data catalog are sent; a broken answer is asked again; a wrong one is repaired; a missing engine falls back to the built-in designer), and the window itself (preview, Try it on a copy of the data, apply in VBA, change and apply again, undo).

CI (`.github/workflows/build.yml`) builds and tests on Linux with Qt 5.15, Linux with Qt 5.9 (an API compatibility check against an older Qt 5), and Windows with MSVC and Qt 5.9. The Linux job also exports the example app and starts the exported program; the Windows job runs the Windows build, takes screenshots, exports the example app, and publishes the zip files as a release.

---

## Project layout

```
src/core/       engine: zip, xlsx, csv, database, importer, analyzer, report, widgets, data binding, sign-in (auth, facesession, winhello),
                transpilers (VBA/C#/Java/C++/R → JS), script API, Python bridge, runtime, exe payload
src/ide/        designer: main window, form canvas, widget palette, property editor, code editor/panel,
                code blocks, data workspace, Excel import wizard, executable export
src/player/     runtime player used for exported apps
src/launcher/   single-file launcher (unpacks and starts a one-file exported app)
src/resources/  JavaScript runtime shims (prelude.js) and the Python bridge (sgab_bridge.py)
examples/       stock_manager, invoice_studio, project_tracker, time_clock, event_checkin (made by tools/make_example_apps.py);
                customer_desk, book_shop, window_gallery (made by tools/make_window_apps.py);
                table_studio (made by tools/make_table_example.py);
                sales_data.xlsx, sales_manager.sgab (+ .db): complete demo app;
                sales_manager_secure.sgab (+ .db): the same app with sign-in, roles and demo accounts
tests/          core and designer test suites, test workbooks
tools/          scripts that generate the sample workbooks and the example project
```

Project files (`.sgab`) are readable JSON (forms, widgets, properties and script modules). The database is stored next to the project as `<name>.db`.

## Credits

Face sign-in uses two public models from the [OpenCV Zoo](https://github.com/opencv/opencv_zoo): YuNet (MIT) finds the face and SFace (Apache 2.0) describes it. `tools/make_face_model.py` packs them into `src/resources/face/face.sgm`; the licences are in `src/resources/face/LICENSE-face-models.txt`.

QR codes are read with [quirc](https://github.com/dlbeer/quirc) (ISC license, changed for tilted, dense and rounded codes) and made with the [QR Code generator library](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki (MIT license); see `src/core/qr/README.md`.

The line icons are [Lucide](https://lucide.dev) (ISC license, see `src/resources/icons/LICENSE-lucide.txt`); `tools/make_icons.py` converts the chosen icons into the built-in icon set, which is drawn without the Qt SVG module. The user-interface font is [Inter](https://rsms.me/inter/) (SIL Open Font License 1.1, see `src/resources/fonts/LICENSE-Inter.txt`), embedded in the builder and in exported apps.
