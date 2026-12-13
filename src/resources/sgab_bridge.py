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
    _send({"type": "call", "id": my_id, "target": target, "method": method, "args": list(args)})
    while True:
        msg = _recv()
        if msg.get("type") == "result" and msg.get("id") == my_id:
            if msg.get("error"):
                raise SgabError(msg["error"])
            return msg.get("value")
        if msg.get("type") == "stop":
            sys.exit(0)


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


class Widget(_Api):
    """A widget of the user's app. Properties map to the widget; anything else is a method call."""

    _props = ("text", "value", "checked", "enabled", "visible", "items",
              "currentIndex", "currentText", "title", "html", "x", "y", "width", "height",
              "fontSize", "bold", "textColor", "background", "toolTip", "styleSheet")

    def __getattr__(self, name):
        if name in Widget._props:
            return _call(object.__getattribute__(self, "_target"), "get", name)
        return _Api.__getattr__(self, name)

    def __setattr__(self, name, value):
        if name.startswith("_"):
            object.__setattr__(self, name, value)
        else:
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


app = App("app")
db = _Api("db")
excel = _Api("excel")
analysis = _Api("analysis")
report = _Api("report")

_ns = {"__name__": "__sgab__", "app": app, "db": db, "excel": excel, "analysis": analysis,
       "report": report, "Widget": Widget, "SgabError": SgabError}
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
                        and k not in _reserved and not isinstance(v, type) and (k not in before or not isinstance(v, Widget))]
            _send({"type": "ready", "handlers": handlers})
        elif kind == "event":
            fn = _ns.get(msg.get("handler"))
            try:
                if callable(fn):
                    _call_handler(fn, msg.get("args", []))
            except BaseException as exc:  # noqa
                if isinstance(exc, SystemExit):
                    raise
                _report_error(exc, "in %s(): " % msg.get("handler"))
            sys.stdout.flush()
            _send({"type": "done"})
        elif kind == "exec":
            try:
                exec(compile(msg.get("code", ""), "<immediate>", "exec"), _ns)
            except BaseException as exc:  # noqa
                if isinstance(exc, SystemExit):
                    raise
                _report_error(exc)
            sys.stdout.flush()
            _send({"type": "done"})
        elif kind == "stop":
            break
    sys.stdout = real_stdout


if __name__ == "__main__":
    main()
