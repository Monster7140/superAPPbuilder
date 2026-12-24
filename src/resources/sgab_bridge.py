# SuperGUIAppBuilder Python bridge.
# Runs the project's Python modules and lets them use the app API
# (app, db, excel, analysis, report and every widget by name) through JSON
# messages on stdin/stdout. Uses only the Python standard library.
import sys
import json
import traceback
import inspect
import io

_proto_out = sys.stdout.buffer if hasattr(sys.stdout, "buffer") else sys.stdout
_proto_in = sys.stdin.buffer if hasattr(sys.stdin, "buffer") else sys.stdin
_next_id = [0]
_results = {}


def _send(obj):
    data = (json.dumps(obj, default=str) + "\n").encode("utf-8")
    _proto_out.write(data)
    _proto_out.flush()


def _recv():
    line = _proto_in.readline()
    if not line:
        sys.exit(0)
    return json.loads(line.decode("utf-8"))


class _PrintWriter(io.TextIOBase):
    """Forwards print() output to the app's Output panel, line by line."""

    def __init__(self):
        self._buf = ""

    def writable(self):
        return True

    def write(self, s):
        self._buf += str(s)
        while "\n" in self._buf:
            line, self._buf = self._buf.split("\n", 1)
            _send({"type": "print", "text": line})
        return len(s)

    def flush(self):
        if self._buf:
            _send({"type": "print", "text": self._buf})
            self._buf = ""


class SgabError(RuntimeError):
    pass


def _call(target, method, *args):
    _next_id[0] += 1
    my_id = _next_id[0]
    _send({"type": "call", "id": my_id, "target": target, "method": method, "args": _args(target, method, args)})
    while my_id not in _results:
        msg = _recv()
        kind = msg.get("type")
        if kind == "result":
            _results[msg.get("id")] = msg      # maybe of an outer call: a handler that waits for a dialog
        elif kind == "stop":
            sys.exit(0)
        else:
            _run(msg)                          # a handler of the dialog this call waits for
    msg = _results.pop(my_id)
    if msg.get("error"):
        raise SgabError(msg["error"])
    return _wrap(msg.get("value"))


class Row(dict):
    """A database row: row['Amount'] and row.Amount both work."""

    def __getattr__(self, name):
        try:
            return self[name]
        except KeyError:
            raise AttributeError(name)

    def __setattr__(self, name, value):
        self[name] = value


class RVector(list):
    """A result of js.RLang.*: a vector with names (q["75%"]) or a table (sales["Amount"], sales[0]["Amount"])."""

    _meta = None

    def __getitem__(self, key):
        if isinstance(key, str):
            if self._meta["__r"] == "table":
                return [row[key] for row in self]
            return list.__getitem__(self, (self._meta.get("names") or []).index(key))
        return list.__getitem__(self, key)


class RDate(str):
    """A date of js.RLang.*, shown as 2026-01-31."""

    _meta = None


def _r_value(v):
    kind = v["__r"]
    if kind == "object":
        return Row((k, _wrap(x)) for k, x in zip(v["keys"], v["values"]))
    if kind == "date":
        out = RDate(v["text"])
    elif kind == "table":
        out = RVector(Row((c, _wrap(x)) for c, x in zip(v["cols"], r)) for r in v["rows"])
    else:
        out = RVector(_wrap(x) for x in v["items"])
    out._meta = dict((k, x) for k, x in v.items() if k not in ("items", "rows"))
    return out


def _args(target, method, args):
    if target == "js" and method.startswith("RLang."):
        return [_plain(a) for a in args]
    return list(args)


def _plain(v):
    """The arguments of a call as JSON: js.RLang.mean stays a function, vectors keep their names."""
    if isinstance(v, _JsPath):
        return {"__js": object.__getattribute__(v, "_path")}
    if isinstance(v, RDate):
        return v._meta
    if isinstance(v, RVector):
        if v._meta["__r"] == "table":
            return dict(v._meta, rows=[[_plain(r.get(c)) for c in v._meta["cols"]] for r in v])
        names = v._meta.get("names")
        return dict(v._meta, items=[_plain(x) for x in v], names=names if names and len(names) == len(v) else None)
    if isinstance(v, (list, tuple)):
        return [_plain(x) for x in v]
    if isinstance(v, dict):
        return dict((k, _plain(x)) for k, x in v.items())
    return v


def _wrap(v):
    if isinstance(v, dict):
        if "__r" in v:
            return _r_value(v)
        return Row((k, _wrap(x)) for k, x in v.items())
    if isinstance(v, list):
        return [_wrap(x) for x in v]
    return v


class _JsPath(object):
    """js.Format(x, "0.00"), js.String.format(...): functions and values of the JavaScript
    runtime that VBA, C#, Java and C++ code use (also used by converted code)."""

    def __init__(self, path):
        object.__setattr__(self, "_path", path)

    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)
        path = object.__getattribute__(self, "_path")
        return _JsPath(path + "." + name if path else name)

    def __call__(self, *args):
        return _call("js", object.__getattribute__(self, "_path"), *args)

    def value(self):
        return _call("js", object.__getattribute__(self, "_path"))


js = _JsPath("")


class _Api(object):
    def __init__(self, target):
        object.__setattr__(self, "_target", target)

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        target = object.__getattribute__(self, "_target")
        return lambda *a: _call(target, name, *a)

    def __repr__(self):
        return "<sgab %s>" % object.__getattribute__(self, "_target")


class _Db(_Api):
    def query(self, sql, *params):
        """Rows as Row dictionaries, with the columns in the order of the SELECT."""
        rows = _call("db", "query", sql, *params)
        cols = _call("db", "queryColumns") if rows else []
        return [Row((c, r[c]) for c in cols if c in r) for r in rows]


class _Excel(_Api):
    def writeSheets(self, path, sheets):
        if isinstance(sheets, dict):
            sheets = [[k, v] for k, v in sheets.items()]   # keeps the order of the sheets
        return _call("excel", "writeSheets", path, sheets)


class Widget(_Api):
    """A widget of the user's app. Properties map to the widget; anything else is a method call."""

    _props = ("text", "value", "checked", "enabled", "visible", "items",
              "currentIndex", "currentText", "title", "html", "x", "y", "width", "height",
              "fontSize", "bold", "textColor", "background", "toolTip", "styleSheet",
              "subtitle", "accent", "variant", "icon", "current", "selected", "bindQuery", "running", "maximum", "minimum")

    def __getattr__(self, name):
        if name in Widget._props:
            return _call(object.__getattribute__(self, "_target"), "get", name)
        return _Api.__getattr__(self, name)

    def __setattr__(self, name, value):
        if name.startswith("_"):
            object.__setattr__(self, name, value)
        else:
            _call(object.__getattribute__(self, "_target"), "set", name, value)


class Form(_Api):
    """A form of the app: OrderDialog.show(data), OrderDialog.close(result), OrderDialog.title = '...'"""

    def __getattr__(self, name):
        if name in ("title", "caption", "visible"):
            return _call(object.__getattribute__(self, "_target"), "get", name)
        return _Api.__getattr__(self, name)

    def __setattr__(self, name, value):
        _call(object.__getattribute__(self, "_target"), "set", name, value)


class App(_Api):
    def widget(self, name):
        return Widget("w:" + str(name))

    def createWidget(self, type, name="", *args):
        """app.createWidget('Button', 'btnGo', x, y, w, h, {'text': 'Go'}) -> the new widget"""
        if isinstance(type, dict):
            opts = dict(type)
            _call("app", "createWidget", opts)
            name = opts.get("name", "")
        else:
            _call("app", "createWidget", type, name, *args)
        if name and name.isidentifier() and name not in _reserved:
            _ns[name] = Widget("w:" + name)
        return Widget("w:" + str(name))

    def removeWidget(self, name):
        _ns.pop(str(name), None)
        return _call("app", "removeWidget", name)

    def print(self, *args):
        print(*args)


# Excel-style sheets, the same model as in VBA: Worksheets("name").Cells(r, c).Value,
# Range("B3").Value, Cells(Rows.Count, 1).End(xlUp).Row. A worksheet is a tab of a
# Spreadsheet widget or a database table (imported or custom sheet).
xlUp, xlDown, xlToLeft, xlToRight = -4162, -4121, -4159, -4161
vbCrLf, vbNewLine, vbLf, vbCr, vbTab = "\r\n", "\n", "\n", "\r", "\t"
vbOKOnly, vbOKCancel, vbYesNoCancel, vbYesNo = 0, 1, 3, 4
vbCritical, vbQuestion, vbExclamation, vbInformation = 16, 32, 48, 64
vbOK, vbCancel, vbYes, vbNo = 1, 2, 6, 7


def _cell_ref(ref):
    col, row = 0, ""
    for ch in str(ref).replace("$", "").strip():
        if ch.isalpha():
            col = col * 26 + (ord(ch.upper()) - 64)
        else:
            row += ch
    return int(row), col


class _Cell(object):
    def __init__(self, sheet, row, col):
        object.__setattr__(self, "_s", sheet)
        object.__setattr__(self, "Row", row)
        object.__setattr__(self, "Column", col)

    @property
    def Value(self):
        return _call("js", "__xlGet", self._s, self.Row, self.Column)

    @Value.setter
    def Value(self, v):
        _call("js", "__xlSet", self._s, self.Row, self.Column, v)

    def __setattr__(self, name, value):
        if name == "Value":
            _call("js", "__xlSet", self._s, self.Row, self.Column, value)
        else:
            raise AttributeError(name)

    def End(self, direction):
        rc = _call("js", "__xlEnd", self._s, self.Row, self.Column, direction)
        return _Cell(self._s, rc[0], rc[1])

    def Offset(self, rows=0, cols=0):
        return _Cell(self._s, self.Row + rows, self.Column + cols)

    def ClearContents(self):
        self.Value = ""

    def __str__(self):
        return str(self.Value)


class _Count(object):
    def __init__(self, sheet, what):
        self._s, self._w = sheet, what

    @property
    def Count(self):
        return _call("js", "__xlCount", self._s, self._w)


class Worksheet(object):
    def __init__(self, name):
        self.Name = name
        self.Rows = _Count(name, "rows")
        self.Columns = _Count(name, "columns")

    def Cells(self, row, col):
        return _Cell(self.Name, int(row), int(col))

    def Range(self, ref):
        r, c = _cell_ref(ref)
        return _Cell(self.Name, r, c)


def Worksheets(name):
    return Worksheet(name)


Sheets = Worksheets


def MsgBox(prompt, buttons=0, title=""):
    if buttons & 4:
        return vbYes if app.confirm(str(prompt), title) else vbNo
    if buttons & 1:
        return vbOK if app.confirm(str(prompt), title) else vbCancel
    app.message(str(prompt), title)
    return vbOK


class Auth(_Api):
    """Sign-in: auth.user, auth.role, auth.signedIn, auth.isAdmin; auth.login(name, password), auth.logout(), ..."""

    _props = {"user": "currentUser", "role": "currentRole", "fullName": "currentFullName", "signedIn": "isLoggedIn",
              "isAdmin": "admin", "required": "loginRequired"}

    def __getattr__(self, name):
        if name in Auth._props:
            return _call("auth", Auth._props[name])
        return _Api.__getattr__(self, name)


app = App("app")
db = _Db("db")
excel = _Excel("excel")
analysis = _Api("analysis")
report = _Api("report")
auth = Auth("auth")
qr = _Api("qr")

_ns = {"__name__": "__sgab__", "app": app, "db": db, "excel": excel, "analysis": analysis,
       "report": report, "auth": auth, "qr": qr, "Widget": Widget, "Form": Form, "SgabError": SgabError, "Row": Row, "js": js,
       "Worksheets": Worksheets, "Sheets": Sheets, "Worksheet": Worksheet, "MsgBox": MsgBox,
       "xlUp": xlUp, "xlDown": xlDown, "xlToLeft": xlToLeft, "xlToRight": xlToRight,
       "vbCrLf": vbCrLf, "vbNewLine": vbNewLine, "vbLf": vbLf, "vbCr": vbCr, "vbTab": vbTab,
       "vbOKOnly": vbOKOnly, "vbOKCancel": vbOKCancel, "vbYesNoCancel": vbYesNoCancel, "vbYesNo": vbYesNo,
       "vbCritical": vbCritical, "vbQuestion": vbQuestion, "vbExclamation": vbExclamation, "vbInformation": vbInformation,
       "vbOK": vbOK, "vbCancel": vbCancel, "vbYes": vbYes, "vbNo": vbNo}
_reserved = set(_ns.keys())


def _report_error(exc, where=""):
    tb = traceback.extract_tb(exc.__traceback__)
    user = [f for f in tb if not f.filename.endswith("sgab_bridge.py") and "sgab_bridge" not in f.filename]
    lines = ["  %s, line %d, in %s" % (f.filename, f.lineno, f.name) for f in user]
    msg = "%s: %s" % (type(exc).__name__, exc)
    if isinstance(exc, SyntaxError):
        msg = "SyntaxError in %s line %s: %s" % (exc.filename, exc.lineno, exc.msg)
    _send({"type": "error", "message": (where + msg) if where else msg, "traceback": "\n".join(lines)})


def _call_handler(fn, args):
    try:
        sig = inspect.signature(fn)
        params = [p for p in sig.parameters.values() if p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD)]
        has_var = any(p.kind == p.VAR_POSITIONAL for p in sig.parameters.values())
        if not has_var:
            args = args[:len(params)]
    except (TypeError, ValueError):
        pass
    return fn(*args)


def main():
    real_stdout = sys.stdout
    sys.stdout = _PrintWriter()
    handlers = []
    while True:
        msg = _recv()
        kind = msg.get("type")
        if kind == "init":
            for name in msg.get("widgets", []):
                if name.isidentifier() and name not in _reserved:
                    _ns[name] = Widget("w:" + name)
            for name in msg.get("forms", []):
                if name.isidentifier() and name not in _ns:
                    _ns[name] = Form("f:" + name)
            before = set(_ns.keys())
            for mod in msg.get("modules", []):
                try:
                    code = compile(mod.get("code", ""), mod.get("name", "module") + ".py", "exec")
                    exec(code, _ns)
                except BaseException as exc:  # noqa
                    if isinstance(exc, SystemExit):
                        raise
                    _report_error(exc)
                sys.stdout.flush()
            handlers = [k for k, v in _ns.items() if callable(v) and not k.startswith("_")
                        and k not in _reserved and not isinstance(v, type) and (k not in before or not isinstance(v, (Widget, Form)))]
            _send({"type": "ready", "handlers": handlers})
        elif kind == "stop":
            break
        else:
            _run(msg)
    sys.stdout = real_stdout


def _run(msg):
    """Runs an event handler, or code of the Immediate window."""
    kind = msg.get("type")
    if kind not in ("event", "exec"):
        return
    try:
        if kind == "exec":
            exec(compile(msg.get("code", ""), "<immediate>", "exec"), _ns)
        else:
            fn = _ns.get(msg.get("handler"))
            if callable(fn):
                _call_handler(fn, msg.get("args", []))
    except BaseException as exc:  # noqa
        if isinstance(exc, SystemExit):
            raise
        if kind == "exec":
            _report_error(exc)
        else:
            _report_error(exc, "in %s(): " % msg.get("handler"))
    sys.stdout.flush()
    _send({"type": "done"})


if __name__ == "__main__":
    main()
