// VS Code style snippets (prefix + body with tab stops) for every script language.
#include "snippets.h"
#include "apicatalog.h"
#include "widgetregistry.h"

#include <QRegExp>
#include <QStringList>

namespace Snippets {

namespace {

// One snippet in every language. An empty body means "not offered in that language".
struct Def {
    const char *prefix, *title, *category, *description;
    const char *js, *py, *vba, *cs, *java, *cpp, *r;
};

const Def kDefs[] = {
    // ------------------------------------------------------------ language constructs
    { "if", "if statement", "Language", "Runs code when a condition is true.",
      "if (${1:condition}) {\n    $0\n}",
      "if ${1:condition}:\n    ${0:pass}",
      "If ${1:condition} Then\n    $0\nEnd If",
      "if (${1:condition})\n{\n    $0\n}",
      "if (${1:condition}) {\n    $0\n}",
      "if (${1:condition}) {\n    $0\n}",
      "if (${1:condition}) {\n    $0\n}" },
    { "ifelse", "if / else", "Language", "Runs one block or the other.",
      "if (${1:condition}) {\n    $2\n} else {\n    $0\n}",
      "if ${1:condition}:\n    ${2:pass}\nelse:\n    ${0:pass}",
      "If ${1:condition} Then\n    $2\nElse\n    $0\nEnd If",
      "if (${1:condition})\n{\n    $2\n}\nelse\n{\n    $0\n}",
      "if (${1:condition}) {\n    $2\n} else {\n    $0\n}",
      "if (${1:condition}) {\n    $2\n} else {\n    $0\n}",
      "if (${1:condition}) {\n    $2\n} else {\n    $0\n}" },
    { "for", "for loop (counter)", "Language", "Repeats code with a counter.",
      "for (var ${1:i} = 0; $1 < ${2:10}; $1++) {\n    $0\n}",
      "for ${1:i} in range(${2:10}):\n    ${0:pass}",
      "Dim ${1:i}\nFor $1 = ${2:1} To ${3:10}\n    $0\nNext $1",
      "for (int ${1:i} = 0; $1 < ${2:10}; $1++)\n{\n    $0\n}",
      "for (int ${1:i} = 0; $1 < ${2:10}; $1++) {\n    $0\n}",
      "for (int ${1:i} = 0; $1 < ${2:10}; $1++) {\n    $0\n}",
      "for (${1:i} in 1:${2:10}) {\n    $0\n}" },
    { "fore", "for each item", "Language", "Repeats code for every item of a list.",
      "${1:items}.forEach(function (${2:item}) {\n    $0\n});",
      "for ${2:item} in ${1:items}:\n    ${0:pass}",
      "Dim ${2:item}\nFor Each $2 In ${1:items}\n    $0\nNext $2",
      "foreach (var ${2:item} in ${1:items})\n{\n    $0\n}",
      "for (Object ${2:item} : ${1:items}) {\n    $0\n}",
      "for (auto ${2:item} : ${1:items}) {\n    $0\n}",
      "for (${2:item} in ${1:items}) {\n    $0\n}" },
    { "while", "while loop", "Language", "Repeats code while a condition is true.",
      "while (${1:condition}) {\n    $0\n}",
      "while ${1:condition}:\n    ${0:pass}",
      "Do While ${1:condition}\n    $0\nLoop",
      "while (${1:condition})\n{\n    $0\n}",
      "while (${1:condition}) {\n    $0\n}",
      "while (${1:condition}) {\n    $0\n}",
      "while (${1:condition}) {\n    $0\n}" },
    { "func", "function", "Language", "A function you can call from handlers.",
      "function ${1:name}(${2}) {\n    $0\n}",
      "def ${1:name}(${2}):\n    ${0:pass}",
      "Function ${1:Name}(${2:value})\n    $0\n    $1 = $2\nEnd Function",
      "double ${1:Name}(double ${2:value})\n{\n    $0\n    return $2;\n}",
      "double ${1:name}(double ${2:value}) {\n    $0\n    return $2;\n}",
      "double ${1:name}(double ${2:value}) {\n    $0\n    return $2;\n}",
      "${1:name} <- function(${2}) {\n    $0\n}" },
    { "sub", "procedure (Sub / void)", "Language", "A procedure without a return value.",
      "function ${1:name}() {\n    $0\n}",
      "def ${1:name}():\n    ${0:pass}",
      "Sub ${1:Name}()\n    $0\nEnd Sub",
      "void ${1:Name}()\n{\n    $0\n}",
      "void ${1:name}() {\n    $0\n}",
      "void ${1:name}() {\n    $0\n}",
      "${1:name} <- function() {\n    $0\n}" },
    { "try", "try / catch", "Language", "Catches errors and shows them instead of stopping.",
      "try {\n    $0\n} catch (e) {\n    app.message('Error: ' + e);\n}",
      "try:\n    ${0:pass}\nexcept Exception as e:\n    app.message('Error: %s' % e)",
      "",
      "try\n{\n    $0\n}\ncatch (Exception ex)\n{\n    MessageBox.Show(\"Error: \" + ex.Message);\n}",
      "try {\n    $0\n} catch (Exception e) {\n    app.message(\"Error: \" + e.getMessage());\n}",
      "try {\n    $0\n} catch (const std::exception &e) {\n    app.message(std::string(\"Error: \") + e.what());\n}",
      "tryCatch({\n    $0\n}, error = function(e) {\n    app\\$message(paste(\"Error:\", conditionMessage(e)))\n})" },
    { "switch", "switch / Select Case", "Language", "Picks a branch by value.",
      "switch (${1:value}) {\ncase ${2:1}:\n    $0\n    break;\ndefault:\n    break;\n}",
      "",
      "Select Case ${1:value}\n    Case ${2:1}\n        $0\n    Case Else\nEnd Select",
      "switch (${1:value})\n{\n    case ${2:1}:\n        $0\n        break;\n    default:\n        break;\n}",
      "switch (${1:value}) {\n    case ${2:1}:\n        $0\n        break;\n    default:\n        break;\n}",
      "switch (${1:value}) {\n    case ${2:1}:\n        $0\n        break;\n    default:\n        break;\n}",
      "switch(${1:value},\n    ${2:\"a\"} = {\n        $0\n    },\n    {\n        # any other value\n    }\n)" },
    { "with", "With block", "Language", "Sets several properties of one widget.",
      "", "",
      "With ${1:Label1}\n    .Text = ${2:\"Hello\"}\n    .Visible = True$0\nEnd With",
      "", "", "",
      0 },
    { "var", "variable", "Language", "Declares a variable.",
      "var ${1:name} = ${2:0};",
      "${1:name} = ${2:0}",
      "Dim ${1:name}\n$1 = ${2:0}",
      "var ${1:name} = ${2:0};",
      "double ${1:name} = ${2:0};",
      "auto ${1:name} = ${2:0};",
      "${1:name} <- ${2:0}" },
    { "list", "list of values", "Language", "A list (array) of values.",
      "var ${1:values} = [${2:1, 2, 3}];",
      "${1:values} = [${2:1, 2, 3}]",
      "Dim ${1:values}\n$1 = Array(${2:1, 2, 3})",
      "var ${1:values} = new List<double> { ${2:1, 2, 3} };",
      "ArrayList<Double> ${1:values} = new ArrayList<Double>();\n$1.add(${2:1.0});",
      "std::vector<double> ${1:values} = { ${2:1, 2, 3} };",
      "${1:values} <- c(${2:1, 2, 3})" },
    { "print", "print to the output panel", "Language", "Writes a line to the Output panel.",
      "print(${1:'Hello'});",
      "print(${1:'Hello'})",
      "Debug.Print ${1:\"Hello\"}",
      "Console.WriteLine(${1:\"Hello\"});",
      "System.out.println(${1:\"Hello\"});",
      "std::cout << ${1:\"Hello\"} << std::endl;",
      "print(${1:\"Hello\"})" },
    // ------------------------------------------------------------ dialogs
    { "msg", "show a message", "Dialogs", "app.message: a message box with OK.",
      "app.message(${1:'Saved'}, ${2:'My app'});",
      "app.message(${1:'Saved'}, ${2:'My app'})",
      "MsgBox ${1:\"Saved\"}, vbInformation, ${2:\"My app\"}",
      "MessageBox.Show(${1:\"Saved\"}, ${2:\"My app\"});",
      "app.message(${1:\"Saved\"}, ${2:\"My app\"});",
      "app.message(${1:\"Saved\"}, ${2:\"My app\"});",
      "app\\$message(${1:\"Saved\"}, ${2:\"My app\"})" },
    { "confirm", "ask Yes / No", "Dialogs", "app.confirm: runs the block only when the user says Yes.",
      "if (app.confirm(${1:'Delete the selected row?'})) {\n    $0\n}",
      "if app.confirm(${1:'Delete the selected row?'}):\n    ${0:pass}",
      "If app.Confirm(${1:\"Delete the selected row?\"}) Then\n    $0\nEnd If",
      "if (app.Confirm(${1:\"Delete the selected row?\"}))\n{\n    $0\n}",
      "if (app.confirm(${1:\"Delete the selected row?\"})) {\n    $0\n}",
      "if (app.confirm(${1:\"Delete the selected row?\"})) {\n    $0\n}",
      "if (app\\$confirm(${1:\"Delete the selected row?\"})) {\n    $0\n}" },
    { "input", "ask for a value", "Dialogs", "app.input: asks the user to type a value.",
      "var ${1:name} = app.input(${2:'Your name?'});\nif ($1) {\n    $0\n}",
      "${1:name} = app.input(${2:'Your name?'})\nif $1:\n    ${0:pass}",
      "Dim ${1:name}\n$1 = app.Input(${2:\"Your name?\"})\nIf $1 <> \"\" Then\n    $0\nEnd If",
      "string ${1:name} = app.Input(${2:\"Your name?\"});\nif (!string.IsNullOrEmpty($1))\n{\n    $0\n}",
      "String ${1:name} = app.input(${2:\"Your name?\"});\nif ($1 != null && !$1.isEmpty()) {\n    $0\n}",
      "std::string ${1:name} = app.input(${2:\"Your name?\"});\nif (!$1.empty()) {\n    $0\n}",
      "${1:name} <- app\\$input(${2:\"Your name?\"})\nif (nchar($1) > 0) {\n    $0\n}" },
    { "openfile", "choose a file to open", "Dialogs", "app.openFile: shows an Open dialog.",
      "var ${1:path} = app.openFile(${2:'Excel (*.xlsx *.csv)'});\nif ($1) {\n    $0\n}",
      "${1:path} = app.openFile(${2:'Excel (*.xlsx *.csv)'})\nif $1:\n    ${0:pass}",
      "Dim ${1:path}\n$1 = app.OpenFile(${2:\"Excel (*.xlsx *.csv)\"})\nIf $1 <> \"\" Then\n    $0\nEnd If",
      "string ${1:path} = app.OpenFile(${2:\"Excel (*.xlsx *.csv)\"});\nif (!string.IsNullOrEmpty($1))\n{\n    $0\n}",
      "String ${1:path} = app.openFile(${2:\"Excel (*.xlsx *.csv)\"});\nif ($1 != null && !$1.isEmpty()) {\n    $0\n}",
      "std::string ${1:path} = app.openFile(${2:\"Excel (*.xlsx *.csv)\"});\nif (!$1.empty()) {\n    $0\n}",
      "${1:path} <- app\\$openFile(${2:\"Excel (*.xlsx *.csv)\"})\nif (nchar($1) > 0) {\n    $0\n}" },
    { "status", "status bar text", "Dialogs", "app.setStatus: shows a text in the status bar.",
      "app.setStatus(${1:'Ready'});",
      "app.setStatus(${1:'Ready'})",
      "app.SetStatus ${1:\"Ready\"}",
      "app.SetStatus(${1:\"Ready\"});",
      "app.setStatus(${1:\"Ready\"});",
      "app.setStatus(${1:\"Ready\"});",
      "app\\$setStatus(${1:\"Ready\"})" },
    { "dialog", "open a pop-up dialog", "Dialogs", "app.openDialog: opens a form as a pop-up window, waits, and returns what its closing button or app.closeForm() gave.",
      "if (app.openDialog(${1:'Form2'}) === ${2:'ok'}) {\n    $0\n}",
      "if app.openDialog(${1:'Form2'}) == ${2:'ok'}:\n    ${0:pass}",
      "If app.OpenDialog(${1:\"Form2\"}) = ${2:\"ok\"} Then\n    $0\nEnd If",
      "if (app.OpenDialog(${1:\"Form2\"}) == ${2:\"ok\"})\n{\n    $0\n}",
      "if (${2:\"ok\"}.equals(app.openDialog(${1:\"Form2\"}))) {\n    $0\n}",
      "if (app.openDialog(${1:\"Form2\"}) == ${2:\"ok\"}) {\n    $0\n}",
      "if (identical(app\\$openDialog(${1:\"Form2\"}), ${2:\"ok\"})) {\n    $0\n}" },
    { "window", "open a second window", "Dialogs", "app.openWindow: opens a form in a window of its own, next to the main window.",
      "app.openWindow(${1:'Form2'});",
      "app.openWindow(${1:'Form2'})",
      "app.OpenWindow ${1:\"Form2\"}",
      "app.OpenWindow(${1:\"Form2\"});",
      "app.openWindow(${1:\"Form2\"});",
      "app.openWindow(${1:\"Form2\"});",
      "app\\$openWindow(${1:\"Form2\"})" },
    { "closeform", "close this dialog or window", "Dialogs", "app.closeForm: closes the dialog or window whose code runs and gives its result to app.openDialog.",
      "app.closeForm(${1:'ok'});",
      "app.closeForm(${1:'ok'})",
      "app.CloseForm ${1:\"ok\"}",
      "app.CloseForm(${1:\"ok\"});",
      "app.closeForm(${1:\"ok\"});",
      "app.closeForm(${1:\"ok\"});",
      "app\\$closeForm(${1:\"ok\"})" },
    { "back", "go back to the last page", "Dialogs", "app.goBack: shows the page that was shown before, like a web browser.",
      "app.goBack();",
      "app.goBack()",
      "app.GoBack",
      "app.GoBack();",
      "app.goBack();",
      "app.goBack();",
      "app\\$goBack()" },
    { "form", "switch to another form", "Dialogs", "app.showForm: shows another form.",
      "app.showForm(${1:'Form2'});",
      "app.showForm(${1:'Form2'})",
      "app.ShowForm ${1:\"Form2\"}",
      "app.ShowForm(${1:\"Form2\"});",
      "app.showForm(${1:\"Form2\"});",
      "app.showForm(${1:\"Form2\"});",
      "app\\$showForm(${1:\"Form2\"})" },
    // ------------------------------------------------------------ database
    { "dbq", "loop over query rows", "Database", "db.query: runs a SELECT and goes through the rows.",
      "var rows = db.query('SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?', [${3:1000}]);\nfor (var i = 0; i < rows.length; i++) {\n    var row = rows[i];\n    print(row['$2']);$0\n}",
      "for row in db.query('SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?', [${3:1000}]):\n    print(row['$2'])$0",
      "Dim row\nFor Each row In db.Query(\"SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?\", ${3:1000})\n    Debug.Print row(\"$2\")$0\nNext row",
      "foreach (var row in db.Query(\"SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?\", ${3:1000}))\n{\n    Console.WriteLine(row[\"$2\"]);$0\n}",
      "for (Map<String, Object> row : db.query(\"SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?\", ${3:1000})) {\n    System.out.println(row.get(\"$2\"));$0\n}",
      "for (auto row : db.query(\"SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?\", ${3:1000})) {\n    std::cout << row[\"$2\"] << std::endl;$0\n}",
      "rows <- db\\$query(\"SELECT * FROM ${1:Sales} WHERE ${2:Amount} > ?\", ${3:1000})\nfor (row in rows) {\n    print(row\\$$2)$0\n}" },
    { "dbs", "one value from a query", "Database", "db.scalar: the first value of a query, e.g. a total.",
      "var ${1:total} = db.scalar('SELECT ${2:SUM(Amount)} FROM ${3:Sales}');",
      "${1:total} = db.scalar('SELECT ${2:SUM(Amount)} FROM ${3:Sales}')",
      "Dim ${1:total}\n$1 = db.Scalar(\"SELECT ${2:SUM(Amount)} FROM ${3:Sales}\")",
      "var ${1:total} = db.Scalar(\"SELECT ${2:SUM(Amount)} FROM ${3:Sales}\");",
      "Object ${1:total} = db.scalar(\"SELECT ${2:SUM(Amount)} FROM ${3:Sales}\");",
      "auto ${1:total} = db.scalar(\"SELECT ${2:SUM(Amount)} FROM ${3:Sales}\");",
      "${1:total} <- db\\$scalar(\"SELECT ${2:SUM(Amount)} FROM ${3:Sales}\")" },
    { "dbi", "insert a row", "Database", "Adds a row to a table.",
      "var ${1:newId} = db.insert('${2:Sales}', { ${3:Product}: ${4:'Lamp'}, ${5:Amount}: ${6:25} });",
      "${1:new_id} = db.insert('${2:Sales}', {'${3:Product}': ${4:'Lamp'}, '${5:Amount}': ${6:25}})",
      "db.Exec \"INSERT INTO ${2:Sales} (${3:Product}, ${5:Amount}) VALUES (?, ?)\", Array(${4:\"Lamp\"}, ${6:25})",
      "db.Exec(\"INSERT INTO ${2:Sales} (${3:Product}, ${5:Amount}) VALUES (?, ?)\", ${4:\"Lamp\"}, ${6:25});",
      "db.exec(\"INSERT INTO ${2:Sales} (${3:Product}, ${5:Amount}) VALUES (?, ?)\", ${4:\"Lamp\"}, ${6:25});",
      "db.exec(\"INSERT INTO ${2:Sales} (${3:Product}, ${5:Amount}) VALUES (?, ?)\", ${4:\"Lamp\"}, ${6:25});",
      "${1:newId} <- db\\$insert(\"${2:Sales}\", list(${3:Product} = ${4:\"Lamp\"}, ${5:Amount} = ${6:25}))" },
    { "dbu", "update rows", "Database", "Changes rows that match a condition.",
      "db.exec('UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?', [${4:30}, ${5:'Lamp'}]);",
      "db.exec('UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?', [${4:30}, ${5:'Lamp'}])",
      "db.Exec \"UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?\", Array(${4:30}, ${5:\"Lamp\"})",
      "db.Exec(\"UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?\", ${4:30}, ${5:\"Lamp\"});",
      "db.exec(\"UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?\", ${4:30}, ${5:\"Lamp\"});",
      "db.exec(\"UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?\", ${4:30}, ${5:\"Lamp\"});",
      "db\\$exec(\"UPDATE ${1:Sales} SET ${2:Amount} = ? WHERE ${3:Product} = ?\", list(${4:30}, ${5:\"Lamp\"}))" },
    { "dbd", "delete rows", "Database", "Deletes rows that match a condition.",
      "db.exec('DELETE FROM ${1:Sales} WHERE ${2:Product} = ?', [${3:'Lamp'}]);",
      "db.exec('DELETE FROM ${1:Sales} WHERE ${2:Product} = ?', [${3:'Lamp'}])",
      "db.Exec \"DELETE FROM ${1:Sales} WHERE ${2:Product} = ?\", ${3:\"Lamp\"}",
      "db.Exec(\"DELETE FROM ${1:Sales} WHERE ${2:Product} = ?\", ${3:\"Lamp\"});",
      "db.exec(\"DELETE FROM ${1:Sales} WHERE ${2:Product} = ?\", ${3:\"Lamp\"});",
      "db.exec(\"DELETE FROM ${1:Sales} WHERE ${2:Product} = ?\", ${3:\"Lamp\"});",
      "db\\$exec(\"DELETE FROM ${1:Sales} WHERE ${2:Product} = ?\", ${3:\"Lamp\"})" },
    { "dbt", "transaction", "Database", "Several changes saved together, or none of them.",
      "db.begin();\ntry {\n    $0\n    db.commit();\n} catch (e) {\n    db.rollback();\n    app.message('Not saved: ' + e);\n}",
      "db.begin()\ntry:\n    ${0:pass}\n    db.commit()\nexcept Exception as e:\n    db.rollback()\n    app.message('Not saved: %s' % e)",
      "db.Begin\n$0\ndb.Commit",
      "db.Begin();\ntry\n{\n    $0\n    db.Commit();\n}\ncatch (Exception ex)\n{\n    db.Rollback();\n    MessageBox.Show(\"Not saved: \" + ex.Message);\n}",
      "db.begin();\ntry {\n    $0\n    db.commit();\n} catch (Exception e) {\n    db.rollback();\n    app.message(\"Not saved: \" + e.getMessage());\n}",
      "db.begin();\ntry {\n    $0\n    db.commit();\n} catch (const std::exception &e) {\n    db.rollback();\n    app.message(std::string(\"Not saved: \") + e.what());\n}",
      "db\\$begin()\ntryCatch({\n    $0\n    db\\$commit()\n}, error = function(e) {\n    db\\$rollback()\n    app\\$message(paste(\"Not saved:\", conditionMessage(e)))\n})" },
    // ------------------------------------------------------------ excel
    { "xlimport", "import an Excel workbook", "Excel", "Asks for a workbook and imports every sheet into tables.",
      "var path = app.openFile('Excel (*.xlsx *.csv)');\nif (path) {\n    var tables = excel.importFile(path, { mode: '${1:replace}' });\n    print('Imported: ' + tables.join(', '));\n    app.refresh();$0\n}",
      "path = app.openFile('Excel (*.xlsx *.csv)')\nif path:\n    tables = excel.importFile(path, {'mode': '${1:replace}'})\n    print('Imported:', tables)\n    app.refresh()$0",
      "Dim path\npath = app.OpenFile(\"Excel (*.xlsx *.csv)\")\nIf path <> \"\" Then\n    excel.ImportFile path\n    app.Refresh$0\nEnd If",
      "string path = app.OpenFile(\"Excel (*.xlsx *.csv)\");\nif (!string.IsNullOrEmpty(path))\n{\n    excel.ImportFile(path);\n    app.Refresh();$0\n}",
      "String path = app.openFile(\"Excel (*.xlsx *.csv)\");\nif (path != null && !path.isEmpty()) {\n    excel.importFile(path);\n    app.refresh();$0\n}",
      "std::string path = app.openFile(\"Excel (*.xlsx *.csv)\");\nif (!path.empty()) {\n    excel.importFile(path);\n    app.refresh();$0\n}",
      "path <- app\\$openFile(\"Excel (*.xlsx *.csv)\")\nif (nchar(path) > 0) {\n    tables <- excel\\$importFile(path, list(mode = \"${1:replace}\"))\n    cat(\"Imported:\", paste(tables, collapse = \", \"), \"\\n\")\n    app\\$refresh()$0\n}" },
    { "xlexport", "export a query to Excel", "Excel", "Saves the result of a query as a new workbook.",
      "var path = app.saveFile('Excel (*.xlsx)', '${1:summary}.xlsx');\nif (path) excel.exportQuery('${2:SELECT * FROM Sales}', path, '${3:Summary}');",
      "path = app.saveFile('Excel (*.xlsx)', '${1:summary}.xlsx')\nif path:\n    excel.exportQuery('${2:SELECT * FROM Sales}', path, '${3:Summary}')",
      "Dim path\npath = app.SaveFile(\"Excel (*.xlsx)\", \"${1:summary}.xlsx\")\nIf path <> \"\" Then excel.ExportQuery \"${2:SELECT * FROM Sales}\", path, \"${3:Summary}\"",
      "string path = app.SaveFile(\"Excel (*.xlsx)\", \"${1:summary}.xlsx\");\nif (!string.IsNullOrEmpty(path)) excel.ExportQuery(\"${2:SELECT * FROM Sales}\", path, \"${3:Summary}\");",
      "String path = app.saveFile(\"Excel (*.xlsx)\", \"${1:summary}.xlsx\");\nif (path != null && !path.isEmpty()) excel.exportQuery(\"${2:SELECT * FROM Sales}\", path, \"${3:Summary}\");",
      "std::string path = app.saveFile(\"Excel (*.xlsx)\", \"${1:summary}.xlsx\");\nif (!path.empty()) excel.exportQuery(\"${2:SELECT * FROM Sales}\", path, \"${3:Summary}\");",
      "path <- app\\$saveFile(\"Excel (*.xlsx)\", \"${1:summary}.xlsx\")\nif (nchar(path) > 0) excel\\$exportQuery(\"${2:SELECT * FROM Sales}\", path, \"${3:Summary}\")" },
    { "xlread", "read a sheet", "Excel", "Reads the rows of a sheet without importing it.",
      "var rows = excel.read('${1:C:/data/book.xlsx}', '${2:Sheet1}');\nfor (var r = 1; r < rows.length; r++) {\n    print(rows[r][0]);$0\n}",
      "rows = excel.read('${1:C:/data/book.xlsx}', '${2:Sheet1}')\nfor row in rows[1:]:\n    print(row[0])$0",
      "Dim rows, r\nrows = excel.Read(\"${1:C:/data/book.xlsx}\", \"${2:Sheet1}\")\nFor Each r In rows\n    Debug.Print r(0)$0\nNext r",
      "var rows = excel.Read(\"${1:C:/data/book.xlsx}\", \"${2:Sheet1}\");\nforeach (var r in rows)\n{\n    Console.WriteLine(r[0]);$0\n}",
      "for (Object r : excel.read(\"${1:C:/data/book.xlsx}\", \"${2:Sheet1}\")) {\n    System.out.println(r);$0\n}",
      "for (auto r : excel.read(\"${1:C:/data/book.xlsx}\", \"${2:Sheet1}\")) {\n    std::cout << r[0] << std::endl;$0\n}",
      "rows <- excel\\$read(\"${1:C:/data/book.xlsx}\", \"${2:Sheet1}\")\nfor (r in seq_along(rows)[-1]) {\n    print(rows[[r]][[1]])$0\n}" },
    // ------------------------------------------------------------ widgets
    { "fillcombo", "fill a drop-down from a query", "Widgets", "Puts the values of a column into a drop-down.",
      "${1:cbo1}.clear();\ndb.query('SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1').forEach(function (r) {\n    $1.addItem(r['$2']);\n});",
      "${1:cbo1}.setItems([r['${2:Region}'] for r in db.query('SELECT DISTINCT $2 FROM ${3:Sales} ORDER BY 1')])",
      "Dim r\n${1:cbo1}.Clear\nFor Each r In db.Query(\"SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1\")\n    $1.AddItem r(\"$2\")\nNext r",
      "${1:cbo1}.Clear();\nforeach (var r in db.Query(\"SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1\"))\n{\n    $1.AddItem(r[\"$2\"]);\n}",
      "${1:cbo1}.clear();\nfor (Map<String, Object> r : db.query(\"SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1\")) {\n    $1.addItem(r.get(\"$2\"));\n}",
      "${1:cbo1}.clear();\nfor (auto r : db.query(\"SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1\")) {\n    $1.addItem(r[\"$2\"]);\n}",
      "${1:cbo1}\\$clear()\nfor (r in db\\$query(\"SELECT DISTINCT ${2:Region} FROM ${3:Sales} ORDER BY 1\")) {\n    $1\\$addItem(r\\$$2)\n}" },
    { "gridq", "show a query in a grid", "Widgets", "Shows the result of a SQL query in a data grid.",
      "${1:grid1}.setQuery('${2:SELECT * FROM Sales}');",
      "${1:grid1}.setQuery('${2:SELECT * FROM Sales}')",
      "${1:grid1}.SetQuery \"${2:SELECT * FROM Sales}\"",
      "${1:grid1}.SetQuery(\"${2:SELECT * FROM Sales}\");",
      "${1:grid1}.setQuery(\"${2:SELECT * FROM Sales}\");",
      "${1:grid1}.setQuery(\"${2:SELECT * FROM Sales}\");",
      "${1:grid1}\\$setQuery(\"${2:SELECT * FROM Sales}\")" },
    { "gridf", "filter a grid", "Widgets", "Shows only the rows that match; '' shows all rows.",
      "${1:grid1}.setFilter(${2:value} ? \"${3:Region} = '\" + $2 + \"'\" : '');",
      "${1:grid1}.setFilter(\"${3:Region} = '%s'\" % ${2:value} if $2 else '')",
      "If ${2:value} <> \"\" Then\n    ${1:grid1}.SetFilter \"${3:Region} = '\" & $2 & \"'\"\nElse\n    $1.SetFilter \"\"\nEnd If",
      "${1:grid1}.SetFilter(${2:value} != \"\" ? \"${3:Region} = '\" + $2 + \"'\" : \"\");",
      "${1:grid1}.setFilter(${2:value} != \"\" ? \"${3:Region} = '\" + $2 + \"'\" : \"\");",
      "${1:grid1}.setFilter(${2:value} != \"\" ? \"${3:Region} = '\" + $2 + \"'\" : \"\");",
      "${1:grid1}\\$setFilter(if (nchar(${2:value}) > 0) paste0(\"${3:Region} = '\", $2, \"'\") else \"\")" },
    { "gridrow", "selected grid row", "Widgets", "Reads the row the user selected in a grid.",
      "var ${2:row} = ${1:grid1}.selectedRow();\nif ($2) {\n    print($2['${3:Product}']);$0\n}",
      "${2:row} = ${1:grid1}.selectedRow()\nif $2:\n    print($2['${3:Product}'])$0",
      "Dim ${2:row}\nSet $2 = ${1:grid1}.SelectedRow()\nDebug.Print $2(\"${3:Product}\")$0",
      "var ${2:row} = ${1:grid1}.SelectedRow();\nConsole.WriteLine($2[\"${3:Product}\"]);$0",
      "Map<String, Object> ${2:row} = ${1:grid1}.selectedRow();\nSystem.out.println($2.get(\"${3:Product}\"));$0",
      "auto ${2:row} = ${1:grid1}.selectedRow();\nstd::cout << $2[\"${3:Product}\"] << std::endl;$0",
      "${2:row} <- ${1:grid1}\\$selectedRow()\nif (!is.null($2)) {\n    print($2\\$${3:Product})$0\n}" },
    { "chartdata", "chart from a query", "Widgets", "Fills a chart with totals per category.",
      "${1:chart1}.setData(db.rows('SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2'));",
      "${1:chart1}.setData(db.rows('SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2'))",
      "${1:chart1}.SetData db.Rows(\"SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2\")",
      "${1:chart1}.SetData(db.Rows(\"SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2\"));",
      "${1:chart1}.setData(db.rows(\"SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2\"));",
      "${1:chart1}.setData(db.rows(\"SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2\"));",
      "${1:chart1}\\$setData(db\\$rows(\"SELECT ${2:Region}, SUM(${3:Amount}) FROM ${4:Sales} GROUP BY $2\"))" },
    { "settext", "set a widget's text", "Widgets", "Changes the text of a label, text box or button.",
      "${1:lblTotal}.text = ${2:'Total: ' + total};",
      "${1:lblTotal}.text = ${2:'Total: %s' % total}",
      "${1:lblTotal}.Text = ${2:\"Total: \" & total}",
      "${1:lblTotal}.Text = ${2:\"Total: \" + total};",
      "${1:lblTotal}.setText(${2:\"Total: \" + total});",
      "${1:lblTotal}.text = ${2:\"Total: \" + std::to_string(total)};",
      "${1:lblTotal}\\$text <- ${2:paste(\"Total:\", total)}" },
    { "newwidget", "create a widget from code", "Widgets", "app.createWidget: adds a widget at run time.",
      "var ${2:btnNew} = app.createWidget('${1:Button}', '$2', ${3:20}, ${4:20}, ${5:140}, ${6:32}, { text: '${7:Click me}' });",
      "${2:btnNew} = app.createWidget('${1:Button}', '$2', ${3:20}, ${4:20}, ${5:140}, ${6:32}, {'text': '${7:Click me}'})",
      "app.CreateWidget \"${1:Button}\", \"${2:btnNew}\", ${3:20}, ${4:20}, ${5:140}, ${6:32}",
      "app.CreateWidget(\"${1:Button}\", \"${2:btnNew}\", ${3:20}, ${4:20}, ${5:140}, ${6:32});",
      "app.createWidget(\"${1:Button}\", \"${2:btnNew}\", ${3:20}, ${4:20}, ${5:140}, ${6:32});",
      "app.createWidget(\"${1:Button}\", \"${2:btnNew}\", ${3:20}, ${4:20}, ${5:140}, ${6:32});",
      "${2:btnNew} <- app\\$createWidget(\"${1:Button}\", \"$2\", ${3:20}, ${4:20}, ${5:140}, ${6:32}, list(text = \"${7:Click me}\"))" },
    { "timer", "start a timer", "Widgets", "Runs the timer's timeout handler every few milliseconds.",
      "${1:timer1}.start(${2:1000});",
      "${1:timer1}.start(${2:1000})",
      "${1:timer1}.Start ${2:1000}",
      "${1:timer1}.Start(${2:1000});",
      "${1:timer1}.start(${2:1000});",
      "${1:timer1}.start(${2:1000});",
      "${1:timer1}\\$start(${2:1000})" },
    { "handler", "event handler", "Widgets", "A handler that runs when the user uses a widget.",
      "function ${1:btnSave}_${2:clicked}() {\n    $0\n}",
      "def ${1:btnSave}_${2:clicked}():\n    ${0:pass}",
      "Sub ${1:btnSave}_${2:Click}()\n    $0\nEnd Sub",
      "void ${1:btnSave}_${2:Click}()\n{\n    $0\n}",
      "void ${1:btnSave}_${2:clicked}() {\n    $0\n}",
      "void ${1:btnSave}_${2:clicked}() {\n    $0\n}",
      "${1:btnSave}_${2:clicked} <- function() {\n    $0\n}" },
    { "start", "app start handler", "Widgets", "Runs once when the app starts.",
      "function app_start() {\n    $0\n}",
      "def app_start():\n    ${0:pass}",
      "Sub App_Start()\n    $0\nEnd Sub",
      "void app_start()\n{\n    $0\n}",
      "void app_start() {\n    $0\n}",
      "void app_start() {\n    $0\n}",
      "app_start <- function() {\n    $0\n}" },
    // ------------------------------------------------------------ report / analysis
    { "report", "build a report", "Report", "A report with a title, KPIs, a chart and the automatic analysis.",
      "report.clear();\nreport.title('${1:Sales report}');\nreport.kpi('${2:Revenue}', db.scalar('SELECT SUM(${3:Amount}) FROM ${4:Sales}'));\nreport.chart('SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5', '${6:bar}', '$2 by $5');\nreport.analysis('$4');\nreport.show();",
      "report.clear()\nreport.title('${1:Sales report}')\nreport.kpi('${2:Revenue}', db.scalar('SELECT SUM(${3:Amount}) FROM ${4:Sales}'))\nreport.chart('SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5', '${6:bar}', '$2 by $5')\nreport.analysis('$4')\nreport.show()",
      "report.Clear\nreport.Title \"${1:Sales report}\"\nreport.Kpi \"${2:Revenue}\", db.Scalar(\"SELECT SUM(${3:Amount}) FROM ${4:Sales}\")\nreport.Chart \"SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5\", \"${6:bar}\", \"$2 by $5\"\nreport.Analysis \"$4\"\nreport.Show",
      "report.Clear();\nreport.Title(\"${1:Sales report}\");\nreport.Kpi(\"${2:Revenue}\", db.Scalar(\"SELECT SUM(${3:Amount}) FROM ${4:Sales}\"));\nreport.Chart(\"SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5\", \"${6:bar}\", \"$2 by $5\");\nreport.Analysis(\"$4\");\nreport.Show();",
      "report.clear();\nreport.title(\"${1:Sales report}\");\nreport.kpi(\"${2:Revenue}\", db.scalar(\"SELECT SUM(${3:Amount}) FROM ${4:Sales}\"));\nreport.chart(\"SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5\", \"${6:bar}\", \"$2 by $5\");\nreport.analysis(\"$4\");\nreport.show();",
      "report.clear();\nreport.title(\"${1:Sales report}\");\nreport.kpi(\"${2:Revenue}\", db.scalar(\"SELECT SUM(${3:Amount}) FROM ${4:Sales}\"));\nreport.chart(\"SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5\", \"${6:bar}\", \"$2 by $5\");\nreport.analysis(\"$4\");\nreport.show();",
      "report\\$clear()\nreport\\$title(\"${1:Sales report}\")\nreport\\$kpi(\"${2:Revenue}\", db\\$scalar(\"SELECT SUM(${3:Amount}) FROM ${4:Sales}\"))\nreport\\$chart(\"SELECT ${5:Region}, SUM($3) FROM $4 GROUP BY $5\", \"${6:bar}\", \"$2 by $5\")\nreport\\$analysis(\"$4\")\nreport\\$show()" },
    { "insights", "insights about a table", "Report", "analysis.insights: short findings about the data.",
      "analysis.insights('${1:Sales}').forEach(function (s) { print(s); });",
      "for s in analysis.insights('${1:Sales}'):\n    print(s)",
      "Dim s\nFor Each s In analysis.Insights(\"${1:Sales}\")\n    Debug.Print s\nNext s",
      "foreach (var s in analysis.Insights(\"${1:Sales}\"))\n{\n    Console.WriteLine(s);\n}",
      "for (Object s : analysis.insights(\"${1:Sales}\")) {\n    System.out.println(s);\n}",
      "for (auto s : analysis.insights(\"${1:Sales}\")) {\n    std::cout << s << std::endl;\n}",
      "for (s in analysis\\$insights(\"${1:Sales}\")) print(s)" },
    // ------------------------------------------------------------ sign-in
    { "role", "only for a role", "Sign-in", "Runs code only for users with a role.",
      "if (auth.hasRole('${1:manager}')) {\n    $0\n}",
      "if auth.hasRole('${1:manager}'):\n    ${0:pass}",
      "If Auth.HasRole(\"${1:manager}\") Then\n    $0\nEnd If",
      "if (Auth.HasRole(\"${1:manager}\"))\n{\n    $0\n}",
      "if (auth.hasRole(\"${1:manager}\")) {\n    $0\n}",
      "if (auth.hasRole(\"${1:manager}\")) {\n    $0\n}",
      "if (auth\\$hasRole(\"${1:manager}\")) {\n    $0\n}" },
    // ------------------------------------------------------------ QR codes
    { "qrscan", "scan a QR code", "QR codes", "Opens the scanner (webcam or picture) and uses the text.",
      "var code = qr.scan();\nif (code !== '') {\n    ${0:app.message(code);}\n}",
      "code = qr.scan()\nif code:\n    ${0:app.message(code)}",
      "Dim code\ncode = qr.Scan()\nIf code <> \"\" Then\n    ${0:MsgBox code}\nEnd If",
      "var code = qr.Scan();\nif (code != \"\")\n{\n    ${0:MessageBox.Show(code);}\n}",
      "String code = qr.scan();\nif (!code.equals(\"\")) {\n    ${0:app.message(code);}\n}",
      "auto code = qr.scan();\nif (code != \"\") {\n    ${0:app.message(code);}\n}",
      "code <- qr\\$scan()\nif (nchar(code) > 0) {\n    ${0:app\\$message(code)}\n}" },
    { "qrread", "read a QR picture", "QR codes", "The text of the QR code in a picture file.",
      "var code = qr.read('${1:picture.png}');\nprint(code !== '' ? code : qr.lastError());",
      "code = qr.read('${1:picture.png}')\nprint(code or qr.lastError())",
      "Dim code\ncode = qr.Read(\"${1:picture.png}\")\nIf code = \"\" Then code = qr.LastError()\nDebug.Print code",
      "var code = qr.Read(\"${1:picture.png}\");\nConsole.WriteLine(code != \"\" ? code : qr.LastError());",
      "String code = qr.read(\"${1:picture.png}\");\nSystem.out.println(!code.equals(\"\") ? code : qr.lastError());",
      "auto code = qr.read(\"${1:picture.png}\");\nstd::cout << (code != \"\" ? code : qr.lastError()) << std::endl;",
      "code <- qr\\$read(\"${1:picture.png}\")\nprint(if (nchar(code) > 0) code else qr\\$lastError())" },
    { "qrsave", "save a QR code", "QR codes", "Saves a text as a QR code: blackWhite, color or layers.",
      "qr.save('${1:https://example.com}', '${2:code.png}', '${3:color}');",
      "qr.save('${1:https://example.com}', '${2:code.png}', '${3:color}')",
      "qr.Save \"${1:https://example.com}\", \"${2:code.png}\", \"${3:color}\"",
      "qr.Save(\"${1:https://example.com}\", \"${2:code.png}\", \"${3:color}\");",
      "qr.save(\"${1:https://example.com}\", \"${2:code.png}\", \"${3:color}\");",
      "qr.save(\"${1:https://example.com}\", \"${2:code.png}\", \"${3:color}\");",
      "qr\\$save(\"${1:https://example.com}\", \"${2:code.png}\", \"${3:color}\")" },
    // ------------------------------------------------------------ R
    { "df", "table as a data frame", "Data", "Reads a query into a data frame.",
      0, 0, 0, 0, 0, 0,
      "${1:df} <- as.data.frame(db\\$query(\"${2:SELECT * FROM Sales}\"))\nsummary($1)" },
    { "agg", "totals per group", "Data", "Adds up a column of a data frame for every group.",
      0, 0, 0, 0, 0, 0,
      "${1:totals} <- aggregate(${2:Amount} ~ ${3:Region}, data = ${4:df}, FUN = ${5:sum})\nprint($1)" },
    { "sapply", "apply a function to every item", "Data", "Calls a function for every item and collects the results.",
      0, 0, 0, 0, 0, 0,
      "${1:result} <- sapply(${2:items}, function(${3:x}) ${0:x})" },
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

const char *bodyFor(const Def &d, const QString &lang)
{
    if (lang == QLatin1String("python")) return d.py;
    if (lang == QLatin1String("vba")) return d.vba;
    if (lang == QLatin1String("csharp")) return d.cs;
    if (lang == QLatin1String("java")) return d.java;
    if (lang == QLatin1String("cpp")) return d.cpp;
    if (lang == QLatin1String("r")) return d.r;
    return d.js;
}

QString slug(const QString &title)
{
    QString s;
    foreach (QChar c, title.toLower()) {
        if (c.isLetterOrNumber()) s += c;
        else if (!s.isEmpty() && !s.endsWith('-')) s += '-';
    }
    while (s.endsWith('-')) s.chop(1);
    return s.left(32);
}

}   // namespace

QString escapeBody(const QString &code)
{
    QString s = code;
    s.replace(QLatin1String("\\"), QLatin1String("\\\\"));
    s.replace(QLatin1String("$"), QLatin1String("\\$"));
    s.replace(QLatin1String("}"), QLatin1String("\\}"));
    return s;
}

QString plainBody(const QString &body)
{
    // ${1:text} -> text, $1 / ${1} -> text of placeholder 1 (or nothing), \x -> x
    QHash<int, QString> defaults;
    QRegExp ph(QStringLiteral("\\$\\{(\\d+):([^}]*)\\}"));
    for (int i = ph.indexIn(body); i >= 0; i = ph.indexIn(body, i + ph.matchedLength()))
        if (!defaults.contains(ph.cap(1).toInt())) defaults.insert(ph.cap(1).toInt(), ph.cap(2));
    QString out;
    for (int i = 0; i < body.size(); ++i) {
        QChar c = body.at(i);
        if (c == '\\' && i + 1 < body.size()) { out += body.at(++i); continue; }
        if (c == '$' && i + 1 < body.size()) {
            if (body.at(i + 1).isDigit()) {
                int j = i + 1;
                while (j < body.size() && body.at(j).isDigit()) ++j;
                out += defaults.value(body.mid(i + 1, j - i - 1).toInt());
                i = j - 1;
                continue;
            }
            if (body.at(i + 1) == '{') {
                int j = i + 2;
                while (j < body.size() && body.at(j).isDigit()) ++j;
                int n = body.mid(i + 2, j - i - 2).toInt();
                int depth = 1, k = j;
                QString text;
                bool hasText = j < body.size() && body.at(j) == ':';
                if (hasText) ++k;
                while (k < body.size()) {
                    if (body.at(k) == '\\' && k + 1 < body.size()) { text += body.at(k + 1); k += 2; continue; }
                    if (body.at(k) == '{') ++depth;
                    if (body.at(k) == '}' && --depth == 0) break;
                    text += body.at(k);
                    ++k;
                }
                out += hasText ? text : defaults.value(n);
                i = k;
                continue;
            }
        }
        out += c;
    }
    return out;
}

QList<CodeSnippet> library(const QString &language)
{
    QList<CodeSnippet> l;
    for (const Def *d = kDefs; d->prefix; ++d) {
        const char *b = bodyFor(*d, language);
        if (!b || !*b) continue;
        CodeSnippet s;
        s.prefix = QString::fromLatin1(d->prefix);
        s.title = QString::fromUtf8(d->title);
        s.category = QString::fromLatin1(d->category);
        s.description = QString::fromUtf8(d->description);
        s.body = QString::fromUtf8(b);
        l << s;
    }
    // the ready-made code blocks (whole examples) as snippets too
    foreach (const Snippet &cb, forLanguage(language)) {
        CodeSnippet s;
        QString group = cb.title.section(':', 0, 0).trimmed();
        QString title = cb.title.section(':', 1).trimmed();
        if (title.isEmpty()) { title = group; group.clear(); }
        s.title = title;
        s.category = QStringLiteral("Code blocks");
        s.description = group.isEmpty() ? title : group + QStringLiteral(": ") + title;
        s.prefix = QStringLiteral("ex-") + slug(group.isEmpty() ? title : group + ' ' + title);
        QString code = cb.code;
        while (code.endsWith('\n')) code.chop(1);
        s.body = escapeBody(code) + QStringLiteral("\n$0");
        l << s;
    }
    return l;
}

QList<CodeSnippet> forWidget(const QString &language, const QString &widget, const QString &type)
{
    QList<CodeSnippet> l;
    const WidgetType *t = WidgetRegistry::instance().type(type);
    if (!t) return l;
    foreach (const QString &ev, t->events) {
        QString stub = handlerStub(language, widget, ev);
        if (stub.startsWith('\n')) stub = stub.mid(1);
        while (stub.endsWith('\n')) stub.chop(1);
        // the placeholder body line becomes the first tab stop
        QStringList lines = stub.split('\n');
        int body = 1;
        if (body < lines.size() && lines.at(body).trimmed() == QLatin1String("{")) ++body;
        if (body < lines.size()) {
            QString indent = lines.at(body).left(lines.at(body).size() - lines.at(body).trimmed().size());
            for (int i = 0; i < lines.size(); ++i) lines[i] = escapeBody(lines.at(i));
            lines[body] = indent + QStringLiteral("${0:") + escapeBody(stub.split('\n').at(body).trimmed()) + QStringLiteral("}");
        }
        CodeSnippet s;
        s.prefix = widget + '_' + ev;
        s.title = QStringLiteral("%1 %2 handler").arg(widget, ev);
        s.category = QStringLiteral("Handlers");
        s.description = QStringLiteral("Runs when %1 (%2) fires '%3'.").arg(widget, t->displayName, ev);
        s.body = lines.join(QStringLiteral("\n"));
        l << s;
    }
    return l;
}

}
