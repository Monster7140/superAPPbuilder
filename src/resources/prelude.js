// ---------------------------------------------------------------------------
// SuperGUIAppBuilder runtime prelude (ES5). Loaded into the script engine before
// user modules. Provides print(), helpers used by translated VBA / C# / Java / C++
// code, and convenient collection/string methods.
// ---------------------------------------------------------------------------
var __END = { end: true };

function __isArray(a) { return Object.prototype.toString.call(a) === '[object Array]'; }

function __pad2(n) { return (n < 10 ? '0' : '') + n; }
function __fmtDate(d) {
    var s = d.getFullYear() + '-' + __pad2(d.getMonth() + 1) + '-' + __pad2(d.getDate());
    if (d.getHours() || d.getMinutes() || d.getSeconds()) s += ' ' + __pad2(d.getHours()) + ':' + __pad2(d.getMinutes()) + ':' + __pad2(d.getSeconds());
    return s;
}

function __str(a) {
    if (a === null || a === undefined) return '';
    if (a instanceof Date) return __fmtDate(a);
    if (typeof a === 'object') {
        if (a instanceof Error) return String(a.message);
        if (a.__items) return '[' + a.__items.map(__str).join(', ') + ']';
        try { return JSON.stringify(a); } catch (e) { return String(a); }
    }
    return String(a);
}

function print() {
    __flush();
    var parts = [];
    for (var i = 0; i < arguments.length; i++) parts.push(__str(arguments[i]));
    app.print(parts.join(' '));
}

function __iter(c) {
    var items;
    if (c === null || c === undefined) items = [];
    else if (__isArray(c)) items = c;
    else if (c.__items) items = c.__items;
    else if (c instanceof __Map) items = Object.keys(c);
    else if (typeof c === 'string') items = c.split('');
    else if (typeof c.length === 'number') { items = []; for (var k = 0; k < c.length; k++) items.push(c[k]); }
    else items = Object.keys(c);
    var i = 0;
    return { next: function () { return i < items.length ? items[i++] : __END; } };
}

function __int(x) { var n = Number(x); if (isNaN(n)) return 0; return n < 0 ? Math.ceil(n) : Math.floor(n); }
function __char(x) { return typeof x === 'number' ? String.fromCharCode(x) : String(x); }
function __idiv(a, b) { return __int(Math.round(Number(a)) / Math.round(Number(b))); }
function __cat() {
    var s = '';
    for (var i = 0; i < arguments.length; i++) {
        var a = arguments[i];
        s += (a === null || a === undefined) ? '' : __str(a);
    }
    return s;
}
function __newArray(n) { var a = []; for (var i = 0; i < n; i++) a.push(null); return a; }
function __dimArray(dims) {
    function mk(k) {
        var a = [];
        for (var i = 0; i <= dims[k]; i++) a.push(k + 1 < dims.length ? mk(k + 1) : null);
        return a;
    }
    return mk(0);
}
function __redim(old, ub, preserve) {
    var a = [];
    for (var i = 0; i <= ub; i++) a.push(preserve && old && i < old.length ? old[i] : null);
    return a;
}

// ------------------------------------------------------------------ number formatting
function __group(intStr) {
    var neg = intStr.charAt(0) === '-';
    if (neg) intStr = intStr.substring(1);
    var out = '';
    while (intStr.length > 3) { out = ',' + intStr.substring(intStr.length - 3) + out; intStr = intStr.substring(0, intStr.length - 3); }
    return (neg ? '-' : '') + intStr + out;
}
function __fixed(x, d, grouping) {
    var s = Number(x).toFixed(d);
    if (!grouping) return s;
    var parts = s.split('.');
    return __group(parts[0]) + (parts.length > 1 ? '.' + parts[1] : '');
}
// .NET style format specifiers: N2, F1, C, P0, D5, X, E2, or custom "#,##0.00", "0.0%"
function __numfmt(x, spec) {
    if (spec === undefined || spec === null || spec === '') return __str(x);
    spec = String(spec);
    if (x instanceof Date) return Format(x, spec);
    var n = Number(x);
    var m = /^([NnFfCcPpDdXxEeGg])(\d*)$/.exec(spec);
    if (m) {
        var p = m[2] === '' ? null : parseInt(m[2], 10);
        switch (m[1].toUpperCase()) {
        case 'N': return __fixed(n, p === null ? 2 : p, true);
        case 'F': return __fixed(n, p === null ? 2 : p, false);
        case 'C': return (n < 0 ? '-$' : '$') + __fixed(Math.abs(n), p === null ? 2 : p, true);
        case 'P': return __fixed(n * 100, p === null ? 2 : p, true) + '%';
        case 'D': var s = String(Math.abs(__int(n))); while (p && s.length < p) s = '0' + s; return (n < 0 ? '-' : '') + s;
        case 'X': return __int(n).toString(16).toUpperCase();
        case 'E': return n.toExponential(p === null ? 6 : p);
        case 'G': return String(n);
        }
    }
    return Format(n, spec);
}
// C# string.Format("{0:N2} {1}", a, b)
function __format(fmt) {
    var args = Array.prototype.slice.call(arguments, 1);
    if (args.length === 1 && __isArray(args[0])) args = args[0];
    return String(fmt).replace(/\{\{|\}\}|\{(\d+)(?:,(-?\d+))?(?::([^}]*))?\}/g, function (all, idx, align, spec) {
        if (all === '{{') return '{';
        if (all === '}}') return '}';
        var v = __numfmt(args[parseInt(idx, 10)], spec);
        if (align) {
            var w = parseInt(align, 10);
            while (v.length < Math.abs(w)) v = w > 0 ? ' ' + v : v + ' ';
        }
        return v;
    });
}
// printf / String.format("%d %.2f %s %,d %5s %%")
function __printf(fmt) {
    var args = Array.prototype.slice.call(arguments, 1);
    var ai = 0;
    return String(fmt).replace(/%([-+0 ,#]*)(\d+)?(?:\.(\d+))?(l{0,2}|h)?([diufFeEgGxXosScbBn%])/g, function (all, flags, width, prec, len, conv) {
        if (conv === '%') return '%';
        if (conv === 'n') return '\n';
        var v = args[ai++];
        var s;
        switch (conv) {
        case 'd': case 'i': case 'u': s = String(__int(v)); if (flags.indexOf(',') >= 0) s = __group(s); break;
        case 'f': case 'F': s = __fixed(v, prec === undefined ? 6 : parseInt(prec, 10), flags.indexOf(',') >= 0); break;
        case 'e': case 'E': s = Number(v).toExponential(prec === undefined ? 6 : parseInt(prec, 10)); break;
        case 'g': case 'G': s = String(Number(v)); break;
        case 'x': s = __int(v).toString(16); break;
        case 'X': s = __int(v).toString(16).toUpperCase(); break;
        case 'o': s = __int(v).toString(8); break;
        case 'c': s = typeof v === 'number' ? String.fromCharCode(v) : String(v); break;
        case 'b': case 'B': s = String(!!v); break;
        default: s = __str(v); if (prec !== undefined) s = s.substring(0, parseInt(prec, 10));
        }
        if (flags.indexOf('+') >= 0 && Number(v) >= 0 && 'dfieEg'.indexOf(conv) >= 0) s = '+' + s;
        if (width) {
            var w = parseInt(width, 10);
            var padChar = flags.indexOf('0') >= 0 && flags.indexOf('-') < 0 ? '0' : ' ';
            while (s.length < w) s = flags.indexOf('-') >= 0 ? s + ' ' : padChar + s;
        }
        return s;
    });
}

// ------------------------------------------------------------------ C++ style output
var __coutBuf = '';
function __cout() {
    for (var i = 0; i < arguments.length; i++) __coutBuf += __str(arguments[i]);
    var idx;
    while ((idx = __coutBuf.indexOf('\n')) >= 0) {
        app.print(__coutBuf.substring(0, idx));
        __coutBuf = __coutBuf.substring(idx + 1);
    }
}
function __flush() { if (__coutBuf.length) { app.print(__coutBuf); __coutBuf = ''; } }
function printf() { __cout(__printf.apply(null, arguments)); }
function puts(s) { print(s); }

// ------------------------------------------------------------------ maps / collections
function __Map() {}
(function () {
    function def(name, fn) { Object.defineProperty(__Map.prototype, name, { value: fn, enumerable: false, writable: true }); }
    function getter(name, fn) { Object.defineProperty(__Map.prototype, name, { get: fn, enumerable: false }); }
    def('put', function (k, v) { this[k] = v; return v; });
    def('Add', function (k, v) { if (Object.prototype.hasOwnProperty.call(this, k)) throw new Error('An item with the same key has already been added: ' + k); this[k] = v; });
    def('get', function (k) { return Object.prototype.hasOwnProperty.call(this, k) ? this[k] : null; });
    def('getOrDefault', function (k, d) { return Object.prototype.hasOwnProperty.call(this, k) ? this[k] : d; });
    def('containsKey', function (k) { return Object.prototype.hasOwnProperty.call(this, k); });
    def('ContainsKey', function (k) { return Object.prototype.hasOwnProperty.call(this, k); });
    def('count', function (k) { return Object.prototype.hasOwnProperty.call(this, k) ? 1 : 0; });
    def('find', function (k) { return Object.prototype.hasOwnProperty.call(this, k) ? k : null; });
    def('remove', function (k) { var v = this[k]; delete this[k]; return v; });
    def('Remove', function (k) { var had = Object.prototype.hasOwnProperty.call(this, k); delete this[k]; return had; });
    def('erase', function (k) { delete this[k]; });
    def('clear', function () { var ks = Object.keys(this); for (var i = 0; i < ks.length; i++) delete this[ks[i]]; });
    def('Clear', function () { this.clear(); });
    def('keySet', function () { return Object.keys(this); });
    def('values', function () { var s = this; return Object.keys(this).map(function (k) { return s[k]; }); });
    def('isEmpty', function () { return Object.keys(this).length === 0; });
    def('empty', function () { return Object.keys(this).length === 0; });
    def('insert', function (pair) { this[pair[0]] = pair[1]; });
    getter('Keys', function () { return Object.keys(this); });
    getter('Values', function () { return this.values(); });
    getter('length', function () { return Object.keys(this).length; });
})();
function __mapOf(pairs) { var m = new __Map(); for (var i = 0; i < pairs.length; i++) m[pairs[i][0]] = pairs[i][1]; return m; }

// VBA Collection (1-based) and Scripting.Dictionary
function Collection() { this.__items = []; this.__keys = {}; }
Collection.prototype.Add = function (item, key) { this.__items.push(item); if (key !== undefined && key !== null) this.__keys[String(key)] = item; };
Collection.prototype.Item = function (i) { return typeof i === 'number' ? this.__items[i - 1] : this.__keys[String(i)]; };
Collection.prototype.Remove = function (i) {
    if (typeof i === 'number') { this.__items.splice(i - 1, 1); return; }
    var item = this.__keys[String(i)]; delete this.__keys[String(i)];
    var idx = this.__items.indexOf(item); if (idx >= 0) this.__items.splice(idx, 1);
};
Object.defineProperty(Collection.prototype, 'Count', { get: function () { return this.__items.length; } });

function Dictionary() { this.__d = {}; this.__k = []; this.CompareMode = 0; }
Dictionary.prototype.Add = function (k, v) { if (this.Exists(k)) throw new Error('This key is already associated with an element of this collection: ' + k); this.__k.push(k); this.__d['$' + k] = v; };
Dictionary.prototype.Exists = function (k) { return Object.prototype.hasOwnProperty.call(this.__d, '$' + k); };
Dictionary.prototype.Item = function (k, v) {
    if (arguments.length > 1) { if (!this.Exists(k)) this.__k.push(k); this.__d['$' + k] = v; return v; }
    return this.Exists(k) ? this.__d['$' + k] : null;
};
Dictionary.prototype.Keys = function () { return this.__k.slice(); };
Dictionary.prototype.Items = function () { var s = this; return this.__k.map(function (k) { return s.__d['$' + k]; }); };
Dictionary.prototype.Remove = function (k) { if (!this.Exists(k)) return; delete this.__d['$' + k]; this.__k.splice(this.__k.indexOf(k), 1); };
Dictionary.prototype.RemoveAll = function () { this.__d = {}; this.__k = []; };
Object.defineProperty(Dictionary.prototype, 'Count', { get: function () { return this.__k.length; } });
Object.defineProperty(Dictionary.prototype, '__items', { get: function () { return this.__k; } });
function CreateObject(name) {
    var n = String(name).toLowerCase();
    if (n === 'scripting.dictionary') return new Dictionary();
    if (n === 'vba.collection') return new Collection();
    throw new Error('CreateObject("' + name + '") is not available. Use db, excel, analysis and report objects instead.');
}

// ------------------------------------------------------------------ Array helpers (C#, Java, C++ style)
(function () {
    function def(name, fn) { if (!Array.prototype[name]) Object.defineProperty(Array.prototype, name, { value: fn, enumerable: false, writable: true }); }
    function key(k) {
        if (k === undefined || k === null) return function (x) { return x; };
        if (typeof k === 'function') return k;
        return function (x) { return x === null || x === undefined ? undefined : x[k]; };
    }
    def('Add', function (x) { this.push(x); });
    def('add', function (a, b) { if (arguments.length > 1) this.splice(a, 0, b); else this.push(a); return true; });
    def('AddRange', function (xs) { for (var i = 0; i < xs.length; i++) this.push(xs[i]); });
    def('addAll', function (xs) { for (var i = 0; i < xs.length; i++) this.push(xs[i]); return true; });
    def('push_back', function (x) { this.push(x); });
    def('emplace_back', function (x) { this.push(x); });
    def('pop_back', function () { return this.pop(); });
    def('front', function () { return this[0]; });
    def('back', function () { return this[this.length - 1]; });
    def('at', function (i) { return this[i]; });
    def('get', function (i) { return this[i]; });
    def('set', function (i, v) { var o = this[i]; this[i] = v; return o; });
    def('Insert', function (i, x) { this.splice(i, 0, x); });
    def('RemoveAt', function (i) { this.splice(i, 1); });
    def('Remove', function (x) { var i = this.indexOf(x); if (i >= 0) { this.splice(i, 1); return true; } return false; });
    def('remove', function (x) {
        if (typeof x === 'number' && x % 1 === 0 && x >= 0 && x < this.length) return this.splice(x, 1)[0];
        var i = this.indexOf(x); if (i >= 0) { this.splice(i, 1); return true; } return false;
    });
    def('Contains', function (x) { return this.indexOf(x) >= 0; });
    def('contains', function (x) { return this.indexOf(x) >= 0; });
    def('IndexOf', function (x) { return this.indexOf(x); });
    def('Clear', function () { this.length = 0; });
    def('clear', function () { this.length = 0; });
    def('isEmpty', function () { return this.length === 0; });
    def('empty', function () { return this.length === 0; });
    def('ToArray', function () { return this.slice(); });
    def('ToList', function () { return this.slice(); });
    def('toArray', function () { return this.slice(); });
    def('Sum', function (k) { var f = key(k), s = 0; for (var i = 0; i < this.length; i++) s += Number(f(this[i])) || 0; return s; });
    def('sum', function (k) { return this.Sum(k); });
    def('Average', function (k) { return this.length ? this.Sum(k) / this.length : 0; });
    def('avg', function (k) { return this.Average(k); });
    def('Max', function (k) { var f = key(k), m = null; for (var i = 0; i < this.length; i++) { var v = f(this[i]); if (m === null || v > m) m = v; } return m; });
    def('Min', function (k) { var f = key(k), m = null; for (var i = 0; i < this.length; i++) { var v = f(this[i]); if (m === null || v < m) m = v; } return m; });
    def('First', function (fn) { for (var i = 0; i < this.length; i++) if (!fn || fn(this[i])) return this[i]; return null; });
    def('Last', function () { return this.length ? this[this.length - 1] : null; });
    def('Where', function (fn) { return this.filter(fn); });
    def('Select', function (fn) { return this.map(key(fn)); });
    def('Any', function (fn) { return fn ? this.some(fn) : this.length > 0; });
    def('All', function (fn) { return this.every(fn); });
    def('Distinct', function () { var out = []; for (var i = 0; i < this.length; i++) if (out.indexOf(this[i]) < 0) out.push(this[i]); return out; });
    def('OrderBy', function (k) { var f = key(k); return this.slice().sort(function (a, b) { var x = f(a), y = f(b); return x < y ? -1 : x > y ? 1 : 0; }); });
    def('OrderByDescending', function (k) { return this.OrderBy(k).reverse(); });
    def('GroupBy', function (k) {
        var f = key(k), groups = {}, order = [];
        for (var i = 0; i < this.length; i++) { var g = __str(f(this[i])); if (!groups[g]) { groups[g] = []; order.push(g); } groups[g].push(this[i]); }
        return order.map(function (g) { return { Key: g, key: g, items: groups[g], Count: groups[g].length }; });
    });
    def('ForEach', function (fn) { this.forEach(fn); });
    Object.defineProperty(Array.prototype, 'Count', { get: function () { return this.length; }, enumerable: false, configurable: true });
    Object.defineProperty(Array.prototype, 'Length', { get: function () { return this.length; }, enumerable: false, configurable: true });
})();

// ------------------------------------------------------------------ String helpers
(function () {
    function def(name, fn) { if (!String.prototype[name]) Object.defineProperty(String.prototype, name, { value: fn, enumerable: false, writable: true }); }
    def('startsWith', function (s) { return this.indexOf(s) === 0; });
    def('endsWith', function (s) { s = String(s); return this.length >= s.length && this.substring(this.length - s.length) === s; });
    def('includes', function (s) { return this.indexOf(s) >= 0; });
    def('contains', function (s) { return this.indexOf(s) >= 0; });
    def('Contains', function (s) { return this.indexOf(s) >= 0; });
    def('StartsWith', function (s) { return this.indexOf(s) === 0; });
    def('EndsWith', function (s) { return this.endsWith(s); });
    def('ToUpper', function () { return this.toUpperCase(); });
    def('ToLower', function () { return this.toLowerCase(); });
    def('Trim', function () { return this.trim(); });
    def('TrimStart', function () { return this.replace(/^\s+/, ''); });
    def('TrimEnd', function () { return this.replace(/\s+$/, ''); });
    def('Substring', function (start, len) { return len === undefined ? this.substring(start) : this.substr(start, len); });
    def('IndexOf', function (s) { return this.indexOf(s); });
    def('LastIndexOf', function (s) { return this.lastIndexOf(s); });
    def('Replace', function (a, b) { return this.split(a).join(b); });
    def('replaceAll', function (a, b) { return this.split(a).join(b); });
    def('Split', function (sep) { return this.split(sep === undefined ? ' ' : sep); });
    def('PadLeft', function (n, c) { var s = String(this); c = c || ' '; while (s.length < n) s = c + s; return s; });
    def('PadRight', function (n, c) { var s = String(this); c = c || ' '; while (s.length < n) s = s + c; return s; });
    def('equals', function (s) { return String(this) === String(s); });
    def('Equals', function (s) { return String(this) === String(s); });
    def('equalsIgnoreCase', function (s) { return String(this).toLowerCase() === String(s).toLowerCase(); });
    def('compareTo', function (s) { return String(this) < s ? -1 : String(this) > s ? 1 : 0; });
    def('isEmpty', function () { return this.length === 0; });
    def('empty', function () { return this.length === 0; });
    def('c_str', function () { return String(this); });
    def('find', function (s, from) { return this.indexOf(s, from || 0); });
    def('ToString', function () { return String(this); });
    def('repeat', function (n) { var s = ''; for (var i = 0; i < n; i++) s += this; return s; });
})();
// 1234567.891.toLocaleString() -> "1,234,567.891" on every PC (the same as the converted VBA/C#/Python code)
Object.defineProperty(Number.prototype, 'toLocaleString', { value: function () {
    var n = Number(this);
    if (!isFinite(n) || Math.abs(n) >= 1e21) return String(n);
    var r = Math.round(Math.abs(n) * 1000) / 1000, parts = String(r).split('.');
    var d = parts[0], out = '';
    while (d.length > 3) { out = ',' + d.slice(-3) + out; d = d.slice(0, -3); }
    out = d + out;
    return (n < 0 && r !== 0 ? '-' : '') + out + (parts.length > 1 ? '.' + parts[1] : '');
}, enumerable: false, writable: true, configurable: true });
Object.defineProperty(Number.prototype, 'ToString', { value: function (spec) { return __numfmt(Number(this), spec); }, enumerable: false });
Object.defineProperty(Boolean.prototype, 'ToString', { value: function () { return this ? 'True' : 'False'; }, enumerable: false });
if (!Date.now) Date.now = function () { return new Date().getTime(); };

// The text of an error: ex.Message (C#), ex.getMessage() (Java), e.what() (C++)
Object.defineProperty(Error.prototype, 'Message', { get: function () { return String(this.message); }, enumerable: false, configurable: true });
Object.defineProperty(Error.prototype, 'getMessage', { value: function () { return String(this.message); }, enumerable: false, writable: true });
Object.defineProperty(Error.prototype, 'what', { value: function () { return String(this.message); }, enumerable: false, writable: true });

// VBA: the error that On Error GoTo / On Error Resume Next caught
var Err = {
    Number: 0, Description: '', Source: '',
    Clear: function () { this.Number = 0; this.Description = ''; this.Source = ''; },
    Raise: function (number, source, description) {
        var e = new Error(description === undefined || description === null ? 'Error ' + number : String(description));
        e.vbaNumber = number;
        e.vbaSource = source;
        throw e;
    },
    Caught: function (e) {
        if (e === null || e === undefined) return;
        this.Number = e.vbaNumber || 1004;
        this.Description = e.message !== undefined ? String(e.message) : String(e);
        this.Source = e.vbaSource || '';
    }
};
var vbObjectError = -2147221504;

// ------------------------------------------------------------------ C# / .NET
var Console = {
    WriteLine: function (f) { if (arguments.length === 0) { print(''); return; } print(arguments.length > 1 ? __format.apply(null, arguments) : __str(f)); },
    Write: function (f) { __cout(arguments.length > 1 ? __format.apply(null, arguments) : __str(f)); },
    ReadLine: function () { return app.input('Input', ''); }
};
var MessageBoxButtons = { OK: 0, OKCancel: 1, YesNoCancel: 3, YesNo: 4 };
var MessageBoxIcon = { None: 0, Error: 16, Question: 32, Warning: 48, Information: 64 };
var DialogResult = { None: 0, OK: 1, Cancel: 2, Yes: 6, No: 7 };
var MessageBox = {
    Show: function (text, caption, buttons) {
        if (buttons === MessageBoxButtons.YesNo || buttons === MessageBoxButtons.YesNoCancel) return app.confirm(__str(text), caption || '') ? DialogResult.Yes : DialogResult.No;
        if (buttons === MessageBoxButtons.OKCancel) return app.confirm(__str(text), caption || '') ? DialogResult.OK : DialogResult.Cancel;
        app.message(__str(text), caption || ''); return DialogResult.OK;
    }
};
var Convert = {
    ToInt32: function (x) { return Math.round(Number(x)); }, ToInt64: function (x) { return Math.round(Number(x)); },
    ToDouble: function (x) { return Number(x); }, ToDecimal: function (x) { return Number(x); }, ToSingle: function (x) { return Number(x); },
    ToString: function (x) { return __str(x); },
    ToBoolean: function (x) { if (typeof x === 'string') return x.toLowerCase() === 'true' || x === '1'; return !!x; },
    ToDateTime: function (x) { return CDate(x); }
};
var int = { Parse: function (s) { var n = parseInt(String(s).replace(/,/g, ''), 10); if (isNaN(n)) throw new Error('Input string was not in a correct format: ' + s); return n; },
            MaxValue: 2147483647, MinValue: -2147483648 };
var long = int;
var double = { Parse: function (s) { var n = parseFloat(String(s).replace(/,/g, '')); if (isNaN(n)) throw new Error('Input string was not in a correct format: ' + s); return n; },
               MaxValue: Number.MAX_VALUE, MinValue: -Number.MAX_VALUE };
var decimal = double, float = double;
var string = function (v) { return __str(v); };       // string("") + x (C++)
(function (members) { for (var k in members) string[k] = members[k]; })({
    IsNullOrEmpty: function (s) { return s === null || s === undefined || String(s) === ''; },
    IsNullOrWhiteSpace: function (s) { return s === null || s === undefined || String(s).trim() === ''; },
    Join: function (sep, arr) { return (__isArray(arr) ? arr : Array.prototype.slice.call(arguments, 1)).map(__str).join(sep); },
    Format: __format, Empty: '', Concat: function () { return __cat.apply(null, arguments); }
});
String.IsNullOrEmpty = string.IsNullOrEmpty;
String.IsNullOrWhiteSpace = string.IsNullOrWhiteSpace;
String.Join = string.Join;
String.Format = __format;
String.Empty = '';
String.format = __printf;
String.join = function (sep, arr) { return (__isArray(arr) ? arr : Array.prototype.slice.call(arguments, 1)).map(__str).join(sep); };
String.valueOf = __str;
var DateTime = {
    get Now() { return new Date(); },
    get Today() { var d = new Date(); return new Date(d.getFullYear(), d.getMonth(), d.getDate()); },
    Parse: function (s) { return CDate(s); }
};
(function () {
    var m = { Round: function (x, d) { var p = Math.pow(10, d || 0); return Math.round(x * p) / p; }, Abs: Math.abs, Max: Math.max, Min: Math.min,
              Sqrt: Math.sqrt, Pow: Math.pow, Floor: Math.floor, Ceiling: Math.ceil, Truncate: __int, Log: Math.log, Log10: function (x) { return Math.log(x) / Math.LN10; },
              Exp: Math.exp, Sin: Math.sin, Cos: Math.cos, Tan: Math.tan, Sign: function (x) { return x > 0 ? 1 : x < 0 ? -1 : 0; } };
    for (var k in m) Math[k] = m[k];
})();

// ------------------------------------------------------------------ Java
var System = {
    out: { println: function (x) { print(arguments.length ? __str(x) : ''); }, print: function (x) { __cout(__str(x)); },
           printf: function () { __cout(__printf.apply(null, arguments)); }, format: function () { __cout(__printf.apply(null, arguments)); } },
    err: { println: function (x) { app.print('ERROR: ' + __str(x)); }, print: function (x) { app.print('ERROR: ' + __str(x)); } },
    currentTimeMillis: function () { return Date.now(); },
    nanoTime: function () { return Date.now() * 1000000; },
    lineSeparator: function () { return '\n'; },
    exit: function () { app.quit(); }
};
var Integer = { parseInt: function (s) { return int.Parse(s); }, valueOf: function (s) { return int.Parse(s); }, MAX_VALUE: 2147483647, MIN_VALUE: -2147483648,
                toString: function (x) { return String(x); } };
var Long = Integer;
var Double = { parseDouble: function (s) { return double.Parse(s); }, valueOf: function (s) { return double.Parse(s); }, MAX_VALUE: Number.MAX_VALUE,
               toString: function (x) { return String(x); }, isNaN: function (x) { return isNaN(x); } };
var Float = Double;
Boolean.parseBoolean = function (s) { return String(s).toLowerCase() === 'true'; };
var Arrays = { asList: function () { return __isArray(arguments[0]) && arguments.length === 1 ? arguments[0].slice() : Array.prototype.slice.call(arguments); },
               toString: function (a) { return '[' + a.map(__str).join(', ') + ']'; }, sort: function (a) { a.sort(function (x, y) { return x < y ? -1 : x > y ? 1 : 0; }); } };
var Collections = { sort: Arrays.sort, reverse: function (a) { a.reverse(); }, max: function (a) { return a.Max(); }, min: function (a) { return a.Min(); } };
var JOptionPane = {
    showMessageDialog: function (parent, msg, title) { app.message(__str(msg), title || ''); },
    showInputDialog: function (a, b) { return app.input(__str(b === undefined ? a : b), ''); },
    showConfirmDialog: function (p, m, t) { return app.confirm(__str(m), t || '') ? 0 : 1; },
    YES_OPTION: 0, NO_OPTION: 1, OK_OPTION: 0
};

// ------------------------------------------------------------------ C++ std
var std = {
    endl: '\n',
    to_string: function (x) { return __str(x); },
    stoi: function (s) { return int.Parse(s); }, stol: function (s) { return int.Parse(s); },
    stod: function (s) { return double.Parse(s); }, stof: function (s) { return double.Parse(s); },
    abs: Math.abs, fabs: Math.abs, max: Math.max, min: Math.min, sqrt: Math.sqrt, pow: Math.pow, round: Math.round, floor: Math.floor, ceil: Math.ceil,
    sort: function (a) { if (__isArray(a)) a.sort(function (x, y) { return x < y ? -1 : x > y ? 1 : 0; }); },
    reverse: function (a) { if (__isArray(a)) a.reverse(); },
    accumulate: function (a, init) { var s = init || 0; for (var i = 0; i < a.length; i++) s += a[i]; return s; },
    getline: function () { return app.input('Input', ''); },
    make_pair: function (a, b) { return [a, b]; }
};
var sqrt = Math.sqrt, pow = Math.pow, fabs = Math.abs, floor = Math.floor, ceil = Math.ceil;

// ------------------------------------------------------------------ VBA
var vbOKOnly = 0, vbOKCancel = 1, vbYesNoCancel = 3, vbYesNo = 4, vbCritical = 16, vbQuestion = 32, vbExclamation = 48, vbInformation = 64;
var vbOK = 1, vbCancel = 2, vbYes = 6, vbNo = 7, vbBinaryCompare = 0, vbTextCompare = 1;
var vbCrLf = '\r\n', vbNewLine = '\n', vbLf = '\n', vbCr = '\r', vbTab = '\t', vbNullString = '';
var Debug = { Print: function () { print.apply(null, arguments); } };
function MsgBox(prompt, buttons, title) {
    buttons = buttons || 0;
    var b = buttons & 7;
    if (b === vbYesNo || b === vbYesNoCancel) return app.confirm(__str(prompt), title || '') ? vbYes : vbNo;
    if (b === vbOKCancel) return app.confirm(__str(prompt), title || '') ? vbOK : vbCancel;
    app.message(__str(prompt), title || '');
    return vbOK;
}
function InputBox(prompt, title, def) { return app.input(__str(prompt), def === undefined ? '' : __str(def), title || ''); }
function Len(s) { return s === null || s === undefined ? 0 : __str(s).length; }
function Left(s, n) { return __str(s).substring(0, n); }
function Right(s, n) { s = __str(s); return n >= s.length ? s : s.substring(s.length - n); }
function Mid(s, start, len) { s = __str(s); return len === undefined ? s.substring(start - 1) : s.substr(start - 1, len); }
function UCase(s) { return __str(s).toUpperCase(); }
function LCase(s) { return __str(s).toLowerCase(); }
function Trim(s) { return __str(s).trim(); }
function LTrim(s) { return __str(s).replace(/^\s+/, ''); }
function RTrim(s) { return __str(s).replace(/\s+$/, ''); }
function InStr(a, b, c, mode) {
    var start = 1, s1 = a, s2 = b;
    if (typeof a === 'number' && c !== undefined) { start = a; s1 = b; s2 = c; }
    s1 = __str(s1); s2 = __str(s2);
    if (mode === vbTextCompare) { s1 = s1.toLowerCase(); s2 = s2.toLowerCase(); }
    return s1.indexOf(s2, start - 1) + 1;
}
function InStrRev(s1, s2) { return __str(s1).lastIndexOf(__str(s2)) + 1; }
function Replace(s, f, r) { return __str(s).split(__str(f)).join(__str(r)); }
function Split(s, d) { s = __str(s); return s === '' ? [] : s.split(d === undefined ? ' ' : d); }
function Join(a, d) { return (a || []).map(__str).join(d === undefined ? ' ' : d); }
function StrReverse(s) { return __str(s).split('').reverse().join(''); }
function StrComp(a, b, mode) { a = __str(a); b = __str(b); if (mode === vbTextCompare) { a = a.toLowerCase(); b = b.toLowerCase(); } return a < b ? -1 : a > b ? 1 : 0; }
function Space(n) { var s = ''; for (var i = 0; i < n; i++) s += ' '; return s; }
function VBString(n, c) { var s = ''; c = __str(c).charAt(0); for (var i = 0; i < n; i++) s += c; return s; }
function Chr(n) { return String.fromCharCode(n); }
function Asc(s) { return __str(s).charCodeAt(0); }
function CStr(x) { return __str(x); }
function Val(s) { var n = parseFloat(__str(s).replace(/\s/g, '')); return isNaN(n) ? 0 : n; }
function CDbl(x) { if (typeof x === 'number') return x; var n = Number(__str(x).replace(/,/g, '')); if (isNaN(n)) throw new Error('Type mismatch: ' + x); return n; }
function CSng(x) { return CDbl(x); }
function CCur(x) { return Math.round(CDbl(x) * 10000) / 10000; }
function CInt(x) { var n = CDbl(x); var r = Math.round(n); if (Math.abs(n % 1) === 0.5) r = 2 * Math.round(n / 2); return r; }
function CLng(x) { return CInt(x); }
function CBool(x) { if (typeof x === 'string') { var l = x.toLowerCase(); return l === 'true' || (l !== 'false' && l !== '' && Number(l) !== 0); } return !!x; }
function CDate(x) {
    if (x instanceof Date) return x;
    if (typeof x === 'number') { var d = new Date(1899, 11, 30); d.setTime(d.getTime() + x * 86400000); return d; }
    var s = __str(x), m = /^(\d{4})-(\d{1,2})-(\d{1,2})(?:[ T](\d{1,2}):(\d{2})(?::(\d{2}))?)?/.exec(s);
    if (m) return new Date(+m[1], +m[2] - 1, +m[3], +(m[4] || 0), +(m[5] || 0), +(m[6] || 0));
    var t = new Date(s);
    if (isNaN(t.getTime())) throw new Error('Type mismatch (not a date): ' + s);
    return t;
}
function DateValue(x) { var d = CDate(x); return new Date(d.getFullYear(), d.getMonth(), d.getDate()); }
function IsNumeric(x) { if (x === null || x === undefined || x === '' || typeof x === 'boolean') return false; return !isNaN(Number(__str(x).replace(/,/g, ''))); }
function IsEmpty(x) { return x === null || x === undefined || x === ''; }
function IsNull(x) { return x === null || x === undefined; }
function IsArray(x) { return __isArray(x); }
function IsObject(x) { return x !== null && typeof x === 'object'; }
function IsDate(x) { try { CDate(x); return true; } catch (e) { return false; } }
function Nz(x, d) { return x === null || x === undefined ? (d === undefined ? '' : d) : x; }
function IIf(c, a, b) { return c ? a : b; }
function Now() { return new Date(); }
function VBDate() { var d = new Date(); return new Date(d.getFullYear(), d.getMonth(), d.getDate()); }
function VBTime() { var d = new Date(); return __pad2(d.getHours()) + ':' + __pad2(d.getMinutes()) + ':' + __pad2(d.getSeconds()); }
function Timer() { var d = new Date(); return d.getHours() * 3600 + d.getMinutes() * 60 + d.getSeconds() + d.getMilliseconds() / 1000; }
function Year(d) { return CDate(d).getFullYear(); }
function Month(d) { return CDate(d).getMonth() + 1; }
function Day(d) { return CDate(d).getDate(); }
function Hour(d) { return CDate(d).getHours(); }
function Minute(d) { return CDate(d).getMinutes(); }
function Second(d) { return CDate(d).getSeconds(); }
function Weekday(d) { return CDate(d).getDay() + 1; }
function MonthName(m, abbr) { var n = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'][m - 1]; return abbr ? n.substring(0, 3) : n; }
function WeekdayName(w, abbr) { var n = ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'][w - 1]; return abbr ? n.substring(0, 3) : n; }
function DateSerial(y, m, d) { return new Date(y, m - 1, d); }
function DateAdd(interval, n, d) {
    var r = new Date(CDate(d).getTime());
    switch (String(interval).toLowerCase()) {
    case 'yyyy': r.setFullYear(r.getFullYear() + n); break;
    case 'q': r.setMonth(r.getMonth() + 3 * n); break;
    case 'm': r.setMonth(r.getMonth() + n); break;
    case 'ww': r.setDate(r.getDate() + 7 * n); break;
    case 'h': r.setHours(r.getHours() + n); break;
    case 'n': r.setMinutes(r.getMinutes() + n); break;
    case 's': r.setSeconds(r.getSeconds() + n); break;
    default: r.setDate(r.getDate() + n);
    }
    return r;
}
function DateDiff(interval, a, b) {
    a = CDate(a); b = CDate(b);
    var ms = b.getTime() - a.getTime();
    switch (String(interval).toLowerCase()) {
    case 'yyyy': return b.getFullYear() - a.getFullYear();
    case 'm': return (b.getFullYear() - a.getFullYear()) * 12 + b.getMonth() - a.getMonth();
    case 'q': return Math.floor(((b.getFullYear() - a.getFullYear()) * 12 + b.getMonth() - a.getMonth()) / 3);
    case 'ww': return __int(ms / 604800000);
    case 'h': return __int(ms / 3600000);
    case 'n': return __int(ms / 60000);
    case 's': return __int(ms / 1000);
    default: return Math.round((Date.UTC(b.getFullYear(), b.getMonth(), b.getDate()) - Date.UTC(a.getFullYear(), a.getMonth(), a.getDate())) / 86400000);
    }
}
function Round(x, d) {                       // a tie goes to the even digit, as in VBA: Round(2.5) = 2
    var p = Math.pow(10, d || 0), y = Number(x) * p, low = Math.floor(y);
    return (y - low === 0.5 ? (low % 2 === 0 ? low : low + 1) : Math.round(y)) / p;
}
function Abs(x) { return Math.abs(x); }
function Int(x) { return Math.floor(Number(x)); }
function Fix(x) { return __int(x); }
function Sqr(x) { return Math.sqrt(x); }
function Exp(x) { return Math.exp(x); }
function Log(x) { return Math.log(x); }
function Sgn(x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }
function Rnd() { return Math.random(); }
function Randomize() {}
function DoEvents() { return 0; }
function Beep() {}
function Hex(x) { return __int(x).toString(16).toUpperCase(); }
function UBound(a, dim) { if (dim && dim > 1) { var x = a; for (var i = 1; i < dim; i++) x = x[0]; return x.length - 1; } return (a && a.__items ? a.__items : a).length - 1; }
function LBound() { return 0; }
function VBArray() { return Array.prototype.slice.call(arguments); }
function TypeName(x) {
    if (x === null) return 'Null'; if (x === undefined) return 'Empty';
    if (typeof x === 'number') return x % 1 === 0 ? 'Long' : 'Double';
    if (typeof x === 'string') return 'String'; if (typeof x === 'boolean') return 'Boolean';
    if (x instanceof Date) return 'Date'; if (__isArray(x)) return 'Variant()'; return 'Object';
}
function FormatNumber(x, d) { return __fixed(x, d === undefined ? 2 : d, true); }
function FormatCurrency(x, d) { return '$' + __fixed(x, d === undefined ? 2 : d, true); }
function FormatPercent(x, d) { return __fixed(Number(x) * 100, d === undefined ? 2 : d, true) + '%'; }
function FormatDateTime(d) { return __fmtDate(CDate(d)); }
function Format(v, fmt) {
    if (fmt === undefined || fmt === null || fmt === '') return __str(v);
    var f = String(fmt), lf = f.toLowerCase();
    if (v instanceof Date || /[yd]|mmm|hh|nn|ss/i.test(f) && !/[#0]/.test(f)) {
        var d = CDate(v);
        if (lf === 'short date') return __fmtDate(new Date(d.getFullYear(), d.getMonth(), d.getDate()));
        if (lf === 'long date') return WeekdayName(d.getDay() + 1) + ', ' + MonthName(d.getMonth() + 1) + ' ' + d.getDate() + ', ' + d.getFullYear();
        return f.replace(/yyyy|yy|mmmm|mmm|mm|m|dddd|ddd|dd|d|hh|h|nn|n|ss|s|AM\/PM/gi, function (t) {
            switch (t.toLowerCase()) {
            case 'yyyy': return String(d.getFullYear());
            case 'yy': return String(d.getFullYear()).substring(2);
            case 'mmmm': return MonthName(d.getMonth() + 1);
            case 'mmm': return MonthName(d.getMonth() + 1, true);
            case 'mm': return __pad2(d.getMonth() + 1);
            case 'm': return String(d.getMonth() + 1);
            case 'dddd': return WeekdayName(d.getDay() + 1);
            case 'ddd': return WeekdayName(d.getDay() + 1, true);
            case 'dd': return __pad2(d.getDate());
            case 'd': return String(d.getDate());
            case 'hh': return __pad2(d.getHours());
            case 'h': return String(d.getHours());
            case 'nn': return __pad2(d.getMinutes());
            case 'n': return String(d.getMinutes());
            case 'ss': return __pad2(d.getSeconds());
            case 's': return String(d.getSeconds());
            default: return d.getHours() < 12 ? 'AM' : 'PM';
            }
        });
    }
    var n = Number(v);
    if (isNaN(n)) return __str(v);
    if (lf === 'currency') return FormatCurrency(n);
    if (lf === 'percent') return FormatPercent(n);
    if (lf === 'standard') return __fixed(n, 2, true);
    if (lf === 'fixed') return __fixed(n, 2, false);
    if (lf === 'general number') return String(n);
    var pct = f.indexOf('%') >= 0;
    if (pct) n = n * 100;
    var m = /([#0,]*)(?:\.([0#]+))?/.exec(f.replace(/[^#0,.]/g, ''));
    var decimals = m && m[2] ? m[2].length : 0;
    var grouping = f.indexOf(',') >= 0;
    var prefix = f.match(/^[^#0,.]*/)[0], suffix = f.match(/[^#0,.%]*%?[^#0,.]*$/)[0];
    return prefix + __fixed(n, decimals, grouping) + (pct && suffix.indexOf('%') < 0 ? '%' : '') + suffix;
}

// ------------------------------------------------------------------ rows with Map-style access
// Rows returned by db.query()/db.current() are plain objects with Java/C# style helpers
// (row.get("Name"), row.containsKey("Name"), row.ContainsKey("Name")) on their prototype.
function __Row() {}
(function () {
    function def(name, fn) { Object.defineProperty(__Row.prototype, name, { value: fn, enumerable: false, writable: true }); }
    def('get', function (k) { return Object.prototype.hasOwnProperty.call(this, k) ? this[k] : null; });
    def('getOrDefault', function (k, d) { return Object.prototype.hasOwnProperty.call(this, k) ? this[k] : d; });
    def('containsKey', function (k) { return Object.prototype.hasOwnProperty.call(this, k); });
    def('ContainsKey', function (k) { return Object.prototype.hasOwnProperty.call(this, k); });
    def('count', function (k) { return Object.prototype.hasOwnProperty.call(this, k) ? 1 : 0; });
    def('keySet', function () { return Object.keys(this); });
    def('Item', function (k) { return this[k]; });
})();
function __rowify(o, cols) {
    if (o === null || typeof o !== 'object' || __isArray(o)) return o;
    var r = new __Row();
    if (cols) for (var i = 0; i < cols.length; i++) if (Object.prototype.hasOwnProperty.call(o, cols[i])) r[cols[i]] = o[cols[i]];   // the order of the query
    for (var k in o) if (Object.prototype.hasOwnProperty.call(o, k)) r[k] = o[k];
    return r;
}
// one row or a list of rows that came from the app (grid1.selectedRow(), the row of an event)
function __rows(v) {
    if (v === null || typeof v !== 'object' || v instanceof __Row) return v;
    if (__isArray(v)) return v.length && Object.prototype.toString.call(v[0]) === '[object Object]' ? v.map(function (o) { return __rowify(o); }) : v;
    return Object.prototype.toString.call(v) === '[object Object]' && Object.getPrototypeOf(v) === Object.prototype ? __rowify(v) : v;
}
(function () {
    if (typeof db === 'undefined' || db === null) return;
    var raw = db, wrapped = {};
    var names = ['rows', 'table', 'scalar', 'exec', 'insert', 'update', 'remove', 'tables', 'columns', 'count', 'hasTable',
                 'createTable', 'dropTable', 'begin', 'commit', 'rollback', 'setCurrent', 'lastError', 'path',
                 'buildSheet', 'previewSheet', 'rebuildSheet', 'rebuildSheets', 'customSheets', 'removeSheet', 'formulaSql',
                 'BuildSheet', 'PreviewSheet', 'RebuildSheet', 'RebuildSheets'];
    for (var k in raw) if (typeof raw[k] === 'function' && names.indexOf(k) < 0 && k !== 'query' && k !== 'current') names.push(k);
    names.forEach(function (n) { if (typeof raw[n] === 'function') wrapped[n] = function () { return raw[n].apply(raw, arguments); }; });
    wrapped.query = function () { 
        var rows = raw.query.apply(raw, arguments);
        var cols = rows.length ? raw.queryColumns() : null;
        return rows.map(function (o) { return __rowify(o, cols); });
     };
    wrapped.current = function (t) { return __rowify(raw.current(t)); };
    wrapped.previewSheet = function () { return raw.previewSheet.apply(raw, arguments).map(function (o) { return __rowify(o); }); };
    db = wrapped;
})();
// excel.writeSheets(path, {name: rows}): the sheets stay in the order of the object's keys
// (Qt before 5.12 sorts the keys of an object literal; [[name, rows], ...] keeps the order everywhere)
(function () {
    if (typeof excel === 'undefined' || excel === null) return;
    var raw = excel, wrapped = {};
    Object.keys(raw).concat(['sheets', 'read', 'readObjects', 'importFile', 'importSheet', 'exportTable', 'exportTables', 'exportQuery', 'exportSource',
                             'write', 'sources', 'lastError']).forEach(function (n) {
        if (!wrapped[n] && typeof raw[n] === 'function') wrapped[n] = function () { return raw[n].apply(raw, arguments); };
    });
    wrapped.readObjects = function () { return __rows(raw.readObjects.apply(raw, arguments)); };
    wrapped.writeSheets = function (path, sheets) {
        if (sheets && typeof sheets === 'object' && !__isArray(sheets)) sheets = Object.keys(sheets).map(function (k) { return [k, sheets[k]]; });
        return raw.writeSheets(path, sheets);
    };
    excel = wrapped;
})();

// Used by the host to call handlers: returns undefined, or the error the handler threw.
function __sgabInvoke(f, args) {
    try {
        f.apply(null, args.map(__rows));          // row.get("Name") works for the row of an event too
    } catch (e) {
        if (e instanceof Error) return e;
        var err = new Error(String(e));
        return err;
    }
    return undefined;
}

// ------------------------------------------------------------------ Excel object model (VBA macros)
// Worksheets("Budget").Range("A1").Value, Cells(r, c), ActiveSheet, UsedRange, End(xlUp)...
// A worksheet is a tab of a Spreadsheet widget (Excel files shown in the GUI) or a database table
// (imported sheets and custom sheets: row 1 = column titles, rows 2.. = records).
var xlUp = -4162, xlDown = -4121, xlToLeft = -4159, xlToRight = -4161;
var xlValues = -4163, xlFormulas = -4123, xlWhole = 1, xlPart = 2;
var __activeSheet = null;

function __colNum(c) {
    if (typeof c === 'number') return c;
    var s = String(c).toUpperCase(), n = 0;
    if (/^\d+$/.test(s)) return Number(s);
    for (var i = 0; i < s.length; i++) n = n * 26 + (s.charCodeAt(i) - 64);
    return n;
}
function __colName(n) { var s = ''; while (n > 0) { var m = (n - 1) % 26; s = String.fromCharCode(65 + m) + s; n = Math.floor((n - 1) / 26); } return s; }
function __parseRef(ref) {
    var m = /^\$?([A-Za-z]+)\$?(\d+)$/.exec(String(ref).trim());
    if (!m) throw new Error('Invalid cell reference "' + ref + '"');
    return { r: Number(m[2]), c: __colNum(m[1]) };
}
function __actionProp(obj, name, fn) {
    // VBA calls methods without parentheses (rng.ClearContents): run on access, stay callable
    Object.defineProperty(obj, name, { get: function () { fn.call(this); return function () {}; }, enumerable: false });
}

function __WidgetSheet(widget, index) { this.__w = widget; this.__i = index; }
__WidgetSheet.prototype.__get = function (r, c) { return this.__w.cell(r, c, this.__i); };
__WidgetSheet.prototype.__set = function (r, c, v) { this.__w.setCell(r, c, v, this.__i); };
__WidgetSheet.prototype.__rows = function () { return Number(this.__w.rowCount(this.__i)); };
__WidgetSheet.prototype.__cols = function () { return Number(this.__w.columnCount(this.__i)); };
__WidgetSheet.prototype.__name = function () { return this.__w.sheets()[this.__i - 1]; };
__WidgetSheet.prototype.__activate = function () { this.__w.selectSheet(this.__i); };

function __TableSheet(table) { this.__t = table; this.__cache = null; }
__TableSheet.prototype.__load = function () {
    if (this.__cache) return this.__cache;
    var cols = db.columns(this.__t).filter(function (c) { return String(c) !== '_id'; });
    var q = 'SELECT "_id", ' + cols.map(function (c) { return '"' + String(c).replace(/"/g, '""') + '"'; }).join(', ') +
            ' FROM "' + this.__t.replace(/"/g, '""') + '" ORDER BY "_id"';
    var rows = db.table(q).rows, ids = [], data = [];
    for (var i = 0; i < rows.length; i++) { ids.push(rows[i][0]); data.push(rows[i].slice(1)); }
    this.__cache = { cols: cols, ids: ids, data: data };
    return this.__cache;
};
__TableSheet.prototype.__get = function (r, c) {
    var d = this.__load();
    if (c < 1 || c > d.cols.length) return '';
    if (r === 1) return d.cols[c - 1];
    var row = d.data[r - 2];
    return row ? (row[c - 1] === null ? '' : row[c - 1]) : '';
};
__TableSheet.prototype.__set = function (r, c, v) {
    var d = this.__load();
    if (r === 1) throw new Error('Row 1 of sheet "' + this.__t + '" holds the column titles');
    if (c < 1 || c > d.cols.length) throw new Error('Sheet "' + this.__t + '" has no column ' + __colName(c));
    var col = d.cols[c - 1], vals = {};
    vals[col] = v;
    while (d.ids.length < r - 1) {      // writing below the last record adds records
        db.exec('INSERT INTO "' + this.__t.replace(/"/g, '""') + '" DEFAULT VALUES');
        var id = db.scalar('SELECT MAX("_id") FROM "' + this.__t.replace(/"/g, '""') + '"');
        d.ids.push(id);
        d.data.push(d.cols.map(function () { return null; }));
    }
    db.update(this.__t, vals, '"_id" = ?', [d.ids[r - 2]]);
    d.data[r - 2][c - 1] = v;
};
__TableSheet.prototype.__rows = function () { var d = this.__load(); return d.data.length + 1; };
__TableSheet.prototype.__cols = function () { return this.__load().cols.length; };
__TableSheet.prototype.__name = function () { return this.__t; };
__TableSheet.prototype.__activate = function () {};

function Worksheet(backend) { this.__b = backend; }
Worksheet.prototype.Range = function (a, b) {
    if (a instanceof __Range) return b instanceof __Range ? new __Range(this, a.__r1, a.__c1, b.__r2, b.__c2) : a;
    var parts = String(a).split(':'), p1 = __parseRef(parts[0]), p2 = parts.length > 1 ? __parseRef(parts[1]) : (b !== undefined ? __parseRef(b) : p1);
    return new __Range(this, Math.min(p1.r, p2.r), Math.min(p1.c, p2.c), Math.max(p1.r, p2.r), Math.max(p1.c, p2.c));
};
Worksheet.prototype.Cells = function (r, c) {
    if (r === undefined) return this.UsedRange;
    return new __Range(this, Number(r), __colNum(c), Number(r), __colNum(c));
};
Object.defineProperty(Worksheet.prototype, 'Name', { get: function () { return this.__b.__name(); } });
Object.defineProperty(Worksheet.prototype, 'UsedRange', { get: function () {
    return new __Range(this, 1, 1, Math.max(1, this.__b.__rows()), Math.max(1, this.__b.__cols()));
} });
Object.defineProperty(Worksheet.prototype, 'Rows', { get: function () { return { Count: 1048576, length: 1048576 }; } });
Object.defineProperty(Worksheet.prototype, 'Columns', { get: function () { return { Count: 16384, length: 16384 }; } });
__actionProp(Worksheet.prototype, 'Activate', function () { __activeSheet = this; this.__b.__activate(); });
__actionProp(Worksheet.prototype, 'Select', function () { __activeSheet = this; this.__b.__activate(); });
__actionProp(Worksheet.prototype, 'Calculate', function () {});
Worksheet.prototype.toString = function () { return this.Name; };

function __Range(ws, r1, c1, r2, c2) { this.__ws = ws; this.__r1 = r1; this.__c1 = c1; this.__r2 = r2; this.__c2 = c2; }
__Range.prototype.__single = function () { return this.__r1 === this.__r2 && this.__c1 === this.__c2; };
Object.defineProperty(__Range.prototype, 'Value', {
    get: function () {
        var b = this.__ws.__b;
        if (this.__single()) return b.__get(this.__r1, this.__c1);
        var out = [];
        for (var r = this.__r1; r <= this.__r2; r++) { var row = []; for (var c = this.__c1; c <= this.__c2; c++) row.push(b.__get(r, c)); out.push(row); }
        return out;
    },
    set: function (v) {
        var b = this.__ws.__b;
        for (var r = this.__r1; r <= this.__r2; r++)
            for (var c = this.__c1; c <= this.__c2; c++) {
                var x = v;
                if (__isArray(v)) { var row = __isArray(v[0]) ? v[r - this.__r1] : v; x = row === undefined ? '' : (__isArray(v[0]) ? row[c - this.__c1] : row[c - this.__c1]); }
                b.__set(r, c, x === undefined ? '' : x);
            }
    }
});
Object.defineProperty(__Range.prototype, 'Value2', Object.getOwnPropertyDescriptor(__Range.prototype, 'Value'));
// Formula: "=SUM(B2:B9)". One formula for many cells moves its references along, like in Excel.
Object.defineProperty(__Range.prototype, 'Formula', {
    get: function () {
        var w = this.__ws.__b.__w, i = this.__ws.__b.__i, v = this.__single() && w ? w.formula(this.__r1, this.__c1, i) : '';
        return v || this.Value;
    },
    set: function (v) {
        var b = this.__ws.__b;
        if (!b.__w || __isArray(v) || String(v).charAt(0) !== '=') { this.Value = v; return; }
        for (var r = this.__r1; r <= this.__r2; r++) for (var c = this.__c1; c <= this.__c2; c++)
            b.__set(r, c, '=' + b.__w.shiftFormula(String(v).slice(1), r - this.__r1, c - this.__c1));
    }
});
// Looks: Range("A1").Font.Bold = True, .Interior.Color = RGB(255, 242, 179), .NumberFormat = "#,##0.00"
__Range.prototype.__look = function (key, value) {
    var b = this.__ws.__b, f = {};
    if (!b.__w) return;                 // tables have no cell formats
    f[key] = value;
    b.__w.setFormat(__colName(this.__c1) + this.__r1 + ':' + __colName(this.__c2) + this.__r2, f, b.__i);
};
function RGB(r, g, b) { return (r & 255) + (g & 255) * 256 + (b & 255) * 65536; }
function __cssColor(v) {                // VBA colours are numbers: red + green * 256 + blue * 65536
    if (typeof v !== 'number') return String(v);
    function h(x) { x = (x & 255).toString(16); return x.length < 2 ? '0' + x : x; }
    return '#' + h(v) + h(v >> 8) + h(v >> 16);
}
Object.defineProperty(__Range.prototype, 'NumberFormat', { get: function () { return ''; }, set: function (v) { this.__look('format', String(v) === 'General' ? '' : String(v)); } });
Object.defineProperty(__Range.prototype, 'HorizontalAlignment', { get: function () { return ''; }, set: function (v) {
    this.__look('align', v === -4108 ? 'center' : v === -4152 ? 'right' : v === -4131 ? 'left' : String(v)); } });
var xlCenter = -4108, xlRight = -4152, xlLeft = -4131;
Object.defineProperty(__Range.prototype, 'Text', { get: function () { var v = this.Value; return v === null || v === undefined ? '' : String(v); } });
Object.defineProperty(__Range.prototype, 'Row', { get: function () { return this.__r1; } });
Object.defineProperty(__Range.prototype, 'Column', { get: function () { return this.__c1; } });
Object.defineProperty(__Range.prototype, 'Count', { get: function () { return (this.__r2 - this.__r1 + 1) * (this.__c2 - this.__c1 + 1); } });
Object.defineProperty(__Range.prototype, 'Rows', { get: function () { var s = this, n = s.__r2 - s.__r1 + 1; return { Count: n, length: n }; } });
Object.defineProperty(__Range.prototype, 'Columns', { get: function () { var s = this, n = s.__c2 - s.__c1 + 1; return { Count: n, length: n }; } });
Object.defineProperty(__Range.prototype, 'Address', { get: function () {
    var a = '$' + __colName(this.__c1) + '$' + this.__r1;
    return this.__single() ? a : a + ':$' + __colName(this.__c2) + '$' + this.__r2;
} });
Object.defineProperty(__Range.prototype, 'Worksheet', { get: function () { return this.__ws; } });
Object.defineProperty(__Range.prototype, 'Font', { get: function () {
    var range = this, font = {};
    ['Bold', 'Italic', 'Underline'].forEach(function (k) { Object.defineProperty(font, k, { get: function () { return false; }, set: function (v) { range.__look(k.toLowerCase(), !!v); } }); });
    Object.defineProperty(font, 'Color', { get: function () { return 0; }, set: function (v) { range.__look('color', __cssColor(v)); } });
    return font;                        // name and size are accepted and ignored
} });
Object.defineProperty(__Range.prototype, 'Interior', { get: function () {
    var range = this, fill = {};
    Object.defineProperty(fill, 'Color', { get: function () { return 16777215; }, set: function (v) { range.__look('background', __cssColor(v)); } });
    return fill;
} });
Object.defineProperty(__Range.prototype, '__items', { get: function () {
    var out = [];
    for (var r = this.__r1; r <= this.__r2; r++) for (var c = this.__c1; c <= this.__c2; c++) out.push(new __Range(this.__ws, r, c, r, c));
    return out;
} });
__Range.prototype.Cells = function (r, c) {
    if (r === undefined) return this;
    if (c === undefined) { var w = this.__c2 - this.__c1 + 1, i = Number(r) - 1; return new __Range(this.__ws, this.__r1 + Math.floor(i / w), this.__c1 + i % w, this.__r1 + Math.floor(i / w), this.__c1 + i % w); }
    var rr = this.__r1 + Number(r) - 1, cc = this.__c1 + __colNum(c) - 1;
    return new __Range(this.__ws, rr, cc, rr, cc);
};
__Range.prototype.Offset = function (r, c) {
    r = Number(r || 0); c = Number(c || 0);
    return new __Range(this.__ws, this.__r1 + r, this.__c1 + c, this.__r2 + r, this.__c2 + c);
};
__Range.prototype.Resize = function (rows, cols) {
    return new __Range(this.__ws, this.__r1, this.__c1, this.__r1 + Number(rows || (this.__r2 - this.__r1 + 1)) - 1, this.__c1 + Number(cols || (this.__c2 - this.__c1 + 1)) - 1);
};
__Range.prototype.End = function (dir) {
    var b = this.__ws.__b, r = this.__r1, c = this.__c1, maxR = Math.max(1, b.__rows()), maxC = Math.max(1, b.__cols());
    function empty(rr, cc) { var v = b.__get(rr, cc); return v === null || v === undefined || v === ''; }
    if (dir === xlUp) { r = Math.min(r, maxR + 1); if (r > 1) r--; while (r > 1 && empty(r, c)) r--; }
    else if (dir === xlDown) { while (r < maxR && !empty(r + 1, c)) r++; }
    else if (dir === xlToLeft) { c = Math.min(c, maxC + 1); if (c > 1) c--; while (c > 1 && empty(r, c)) c--; }
    else if (dir === xlToRight) { while (c < maxC && !empty(r, c + 1)) c++; }
    return new __Range(this.__ws, r, c, r, c);
};
__actionProp(__Range.prototype, 'ClearContents', function () { this.Value = ''; });
__actionProp(__Range.prototype, 'Clear', function () { this.Value = ''; });
__actionProp(__Range.prototype, 'Select', function () {});
__actionProp(__Range.prototype, 'Activate', function () {});
__actionProp(__Range.prototype, 'AutoFit', function () {});
__Range.prototype.valueOf = function () { var v = this.Value; return __isArray(v) ? String(v) : v; };
__Range.prototype.toString = function () { return this.Text; };

function __spreadsheets() {
    var out = [], names = app.widgets();
    for (var i = 0; i < names.length; i++) { var w = app.widget(names[i]); if (w && w.type === 'Spreadsheet') out.push(w); }
    return out;
}
function __sheetOf(widget, index) {
    // a Spreadsheet bound to a table shows that table: macros write to the table itself
    var bound = widget.get('bindTable');
    if (bound && !widget.get('filePath')) return new Worksheet(new __TableSheet(String(bound)));
    return new Worksheet(new __WidgetSheet(widget, index));
}
function Worksheets(which) {
    var sheets = __spreadsheets();
    if (typeof which === 'number') {
        if (sheets.length && which >= 1 && which <= sheets[0].sheets().length) return __sheetOf(sheets[0], which);
        var tables = db.tables();
        if (which >= 1 && which <= tables.length) return new Worksheet(new __TableSheet(tables[which - 1]));
        throw new Error('Worksheets(' + which + '): no such sheet');
    }
    var name = String(which), lower = name.toLowerCase();
    for (var s = 0; s < sheets.length; s++) {
        var tabs = sheets[s].sheets();
        for (var t = 0; t < tabs.length; t++) {
            var tab = String(tabs[t]).toLowerCase();
            if (tab === lower || tab.split(' / ').pop() === lower) return __sheetOf(sheets[s], t + 1);
        }
    }
    var all = db.tables();
    for (var k = 0; k < all.length; k++) if (String(all[k]).toLowerCase() === lower) return new Worksheet(new __TableSheet(String(all[k])));
    throw new Error('Worksheet "' + name + '" not found (no Spreadsheet tab or table with that name)');
}
var Sheets = Worksheets;
// Used by Python code (Worksheets(...) in Python calls these through the bridge).
function __xlGet(sheet, r, c) { return Worksheets(sheet).Cells(r, c).Value; }
function __xlSet(sheet, r, c, v) { Worksheets(sheet).Cells(r, c).Value = v; }
function __xlEnd(sheet, r, c, dir) { var x = Worksheets(sheet).Cells(r, c).End(dir); return [x.Row, x.Column]; }
function __xlCount(sheet, what) { return what === 'columns' ? 16384 : 1048576; }
function __activeWorksheet() {
    if (__activeSheet) return __activeSheet;
    var sheets = __spreadsheets();
    for (var i = 0; i < sheets.length; i++) {
        var idx = Number(sheets[i].currentIndex);
        if (sheets[i].sheets().length) return __sheetOf(sheets[i], (idx >= 0 ? idx : 0) + 1);
    }
    throw new Error('ActiveSheet: there is no Spreadsheet widget with a sheet (use Worksheets("name") for tables)');
}
(function (g) {
    Object.defineProperty(g, 'ActiveSheet', { get: __activeWorksheet, configurable: true });
    var wb = { Worksheets: Worksheets, Sheets: Worksheets };
    Object.defineProperty(wb, 'ActiveSheet', { get: __activeWorksheet });
    Object.defineProperty(wb, 'Name', { get: function () { return app.name(); } });
    g.ThisWorkbook = wb;
    g.ActiveWorkbook = wb;
    g.Application = { Run: function (n) { return app.runMacro(n); }, ScreenUpdating: true, DisplayAlerts: true, EnableEvents: true, Calculation: 0,
                      Worksheets: Worksheets, Sheets: Worksheets, ThisWorkbook: wb, ActiveWorkbook: wb };
    Object.defineProperty(g.Application, 'ActiveSheet', { get: __activeWorksheet });
    // Excel worksheet functions used from VBA: Application.Max(1, x), WorksheetFunction.Sum(a, b)
    function __nums(args) {
        var out = [];
        for (var i = 0; i < args.length; i++) {
            var a = args[i];
            if (a && typeof a === 'object' && typeof a.length === 'number') { for (var j = 0; j < a.length; j++) if (a[j] !== '' && a[j] !== null && !isNaN(Number(a[j]))) out.push(Number(a[j])); }
            else if (a !== '' && a !== null && a !== undefined && !isNaN(Number(a))) out.push(Number(a));
        }
        return out;
    }
    var wf = {
        Max: function () { var n = __nums(arguments); return n.length ? Math.max.apply(null, n) : 0; },
        Min: function () { var n = __nums(arguments); return n.length ? Math.min.apply(null, n) : 0; },
        Sum: function () { return __nums(arguments).reduce(function (a, b) { return a + b; }, 0); },
        Average: function () { var n = __nums(arguments); return n.length ? n.reduce(function (a, b) { return a + b; }, 0) / n.length : 0; },
        Count: function () { return __nums(arguments).length; },
        Round: function (x, d) { var f = Math.pow(10, d || 0); return Math.round(Number(x) * f) / f; }
    };
    for (var k in wf) g.Application[k] = wf[k];
    g.WorksheetFunction = wf;
    g.Application.WorksheetFunction = wf;
})(this);
function Range(a, b) { return __activeWorksheet().Range(a, b); }
function Cells(r, c) { return __activeWorksheet().Cells(r, c); }

// Key/value objects from converted code: MapOf("name", "x", "from", "Sales") in VBA, mapOf(...) in Java.
function MapOf() { var m = new __Map(); for (var i = 0; i + 1 < arguments.length; i += 2) m[__str(arguments[i])] = arguments[i + 1]; return m; }
var mapOf = MapOf;
