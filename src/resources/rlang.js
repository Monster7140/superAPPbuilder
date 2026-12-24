// ---------------------------------------------------------------------------
// Runtime of R modules (ES5). R code is translated to JavaScript by
// src/core/rtranslator.cpp and calls the functions of RLang. No R installation is needed.
//
// Values: a vector is an array (a single value can be the plain value), NA is null, NULL is
// undefined, a named list is an object, a data frame is an array of row objects (what
// db$query returns), names of a vector are kept in a hidden property. Assigning into a
// vector, list or data frame changes a copy, as in R; widgets and app objects are changed
// themselves.
//
// The other languages can call these functions too: RLang.median(values).
// ---------------------------------------------------------------------------
var RLang = {};
var __R = RLang;
(function (R) {
    var global = this;
    var hop = Object.prototype.hasOwnProperty;
    var hide = function (o, k, v) { Object.defineProperty(o, k, { value: v, enumerable: false, configurable: true, writable: true }); return o; };
    function fail(msg) { throw new Error(msg); }

    // ------------------------------------------------------------------ kinds of values
    function isArr(x) { return __isArray(x); }
    function isDate(x) { return Object.prototype.toString.call(x) === '[object Date]'; }
    function isObj(x) {       // a named list or a row of a data frame (not a widget, a sheet or an app object)
        if (x === null || typeof x !== 'object' || isArr(x) || isDate(x)) return false;
        if (x instanceof __Row || x instanceof __Map) return true;
        var p = Object.getPrototypeOf(x);
        return p === null || p === Object.prototype;
    }
    // lists that come from the app (QStringList...) look like arrays but are not
    function isSeq(x) { return x !== null && typeof x === 'object' && !isArr(x) && !isObj(x) && !isDate(x) && typeof x.length === 'number' && (x.length === 0 || x[0] !== undefined); }
    function A(x) {           // the elements as an array
        if (isArr(x)) return x;
        if (x === undefined) return [];
        if (isObj(x)) { var ks = Object.keys(x), o = []; for (var i = 0; i < ks.length; i++) o.push(x[ks[i]]); return o; }
        if (isSeq(x)) return Array.prototype.slice.call(x);
        return [x];
    }
    function isDf(x) { return isArr(x) && (hop.call(x, '__cols') || (x.length > 0 && isObj(x[0]) && !x.__list)); }
    function namesOf(x) {
        if (isObj(x)) return Object.keys(x);
        if (isArr(x) && x.__names) return x.__names;
        return undefined;
    }
    function setNames(a, n) { if (n && isArr(a)) hide(a, '__names', n); return a; }
    function one(a) { return isArr(a) && a.length === 1 ? a[0] : a; }
    function oneAtom(a) { return a.length === 1 && isAtom(a[0]) ? a[0] : a; }
    function asList(a) { return hide(a, '__list', true); }
    function colsOf(df) {
        if (hop.call(df, '__cols')) return df.__cols;
        return df.length ? Object.keys(df[0]) : [];
    }
    function mkDf(rows, cols) { return cols ? hide(rows, '__cols', cols) : rows; }
    // rows that were selected from a table keep their number, as in R
    function rowName(df, i) { return df.__rows ? df.__rows[i] : String(i + 1); }
    function keepRows(rows, from, pos) { return rows.length ? hide(rows, '__rows', pos.map(function (p) { return p >= 0 && p < from.length ? rowName(from, p) : 'NA'; })) : rows; }
    function newObj() { return new __Map(); }
    function copyObj(o) { var c = o instanceof __Row ? new __Row() : newObj(), k = Object.keys(o); for (var i = 0; i < k.length; i++) c[k[i]] = o[k[i]]; return c; }
    function copyArr(a) {
        var c = a.slice();
        if (a.__names) hide(c, '__names', a.__names.slice());
        if (a.__list) hide(c, '__list', true);
        if (hop.call(a, '__cols')) hide(c, '__cols', a.__cols.slice());
        if (a.__rows) hide(c, '__rows', a.__rows.slice());
        if (a.__table) hide(c, '__table', true);
        return c;
    }
    function isNA(v) { return v === null || v === undefined || (typeof v === 'number' && v !== v); }
    function isAtom(v) { return v === null || v === undefined || typeof v !== 'object' || isDate(v); }

    // ------------------------------------------------------------------ text of values
    function trimZeros(s) { return s.indexOf('.') < 0 ? s : s.replace(/0+$/, '').replace(/\.$/, ''); }
    // toFixed() as R rounds: a tie goes to the even digit (0.125 -> 0.12)
    function fixed(x, dec) {
        var t = x.toFixed(dec);
        if (dec > 15 || x % 1 === 0) return t;
        var more = x.toFixed(20);
        if (!/^50*$/.test(more.substring(more.indexOf('.') + 1 + dec))) return t;
        var down = more.substring(0, more.indexOf('.') + (dec ? 1 + dec : 0));
        return /[02468]$/.test(down) ? down : t;
    }
    // digits: significant digits. Large and small numbers are written out (no 1e+05 for 100000).
    function numText(x, digits) {
        if (x !== x) return 'NaN';
        if (x === Infinity) return 'Inf';
        if (x === -Infinity) return '-Inf';
        if (x === 0) return '0';
        var ax = Math.abs(x);
        if (ax >= 1e15 || ax < 1e-5) {
            var e = x.toExponential(Math.max(0, digits - 1)).split('e');
            var ex = e[1].charAt(0) === '-' ? '-' : '+', ed = e[1].replace(/^[+-]/, '');
            return trimZeros(e[0]) + 'e' + ex + (ed.length < 2 ? '0' + ed : ed);
        }
        var mag = Math.floor(Math.log(ax) / Math.LN10 + 1e-12) + 1, dec = Math.max(0, digits - mag);
        return trimZeros(fixed(x, Math.min(dec, 20)));
    }
    function dateText(d) { return d.__date ? d.getFullYear() + '-' + __pad2(d.getMonth() + 1) + '-' + __pad2(d.getDate()) : __fmtDate(d); }
    function chr(v, digits) {
        if (v === null || v === undefined) return 'NA';
        if (typeof v === 'string') return v;
        if (typeof v === 'number') return numText(v, digits || 15);
        if (typeof v === 'boolean') return v ? 'TRUE' : 'FALSE';
        if (isDate(v)) return dateText(v);
        if (isArr(v)) return v.length === 1 ? chr(v[0], digits) : 'c(' + v.map(function (x) { return quoted(x); }).join(', ') + ')';
        if (isObj(v)) return 'list(' + Object.keys(v).map(function (k) { return k + ' = ' + quoted(v[k]); }).join(', ') + ')';
        return __str(v);
    }
    function quoted(v) { return isDate(v) ? '"' + chr(v) + '"' : typeof v === 'string' ? '"' + v.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n') + '"' : chr(v); }
    function spaces(n) { var s = ''; while (s.length < n) s += ' '; return s; }
    function padL(s, w) { return spaces(w - s.length) + s; }
    function padR(s, w) { return s + spaces(w - s.length); }
    // numbers of one column share the number of decimals
    function numColumn(vals, digits) {
        var dec = 0, plain = true, i, t;
        for (i = 0; i < vals.length; i++) {
            if (typeof vals[i] !== 'number' || !isFinite(vals[i])) continue;
            t = numText(vals[i], digits);
            if (t.indexOf('e') >= 0) { plain = false; break; }
            var p = t.indexOf('.');
            if (p >= 0) dec = Math.max(dec, t.length - p - 1);
        }
        return vals.map(function (v) {
            if (typeof v !== 'number' || !isFinite(v) || !plain) return chr(v, digits);
            return fixed(v, Math.min(dec, 15));
        });
    }
    function allNum(a) { for (var i = 0; i < a.length; i++) if (typeof a[i] !== 'number' && a[i] !== null && a[i] !== undefined) return false; return true; }
    function cells(a, quote) {
        if (allNum(a)) return numColumn(a, 7);
        return a.map(function (v) { return quote ? quoted(v) : (isAtom(v) ? chr(v, 7) : chr(v)); });
    }
    function maxLen(a) { var m = 0; for (var i = 0; i < a.length; i++) m = Math.max(m, a[i].length); return m; }
    function lines(x, prefix) {
        var i, out = [];
        if (x === undefined) return ['NULL'];
        if (x && x.__summary && isObj(x)) return Object.keys(x).length ? summaryTable(x) : ['list()'];
        if (isDf(x)) {
            var cols = colsOf(x);
            if (!x.length) return ['[1] ' + cols.join(' '), '<0 rows>'];
            var rn = x.map(function (r, k) { return rowName(x, k); }), rw = maxLen(rn), row = spaces(rw), body = rn.map(function (n) { return padR(n, rw); });
            cols.forEach(function (c) {
                var cs = cells(x.map(function (r) { return r[c]; }), false), w = Math.max(c.length, maxLen(cs));
                row += ' ' + padL(c, w);
                for (var k = 0; k < cs.length; k++) body[k] += ' ' + padL(cs[k], w);
            });
            return [row].concat(body);
        }
        if (isObj(x) || (isArr(x) && ((x.__list && !x.__empty) || x.some(function (v) { return !isAtom(v); })))) {
            var ks = isObj(x) ? Object.keys(x) : null, vs = A(x);
            if (!vs.length) return ['list()'];
            for (i = 0; i < vs.length; i++) {
                var head = (prefix || '') + (ks ? '$' + (/^[A-Za-z.][\w.]*$/.test(ks[i]) ? ks[i] : '`' + ks[i] + '`') : '[[' + (i + 1) + ']]');
                out.push(head);
                out = out.concat(vs[i] === undefined ? ['NULL'] : isAtom(vs[i]) ? lines([vs[i]]) : lines(vs[i], head));
                out.push('');
            }
            return out;
        }
        if (isArr(x)) {
            if (!x.length) return [x.__empty || 'character(0)'];
            var nm = x.__names, cs = x.__summary ? summaryCells(x) : cells(x, !nm || !allNum(x));
            if (nm) {
                var w = Math.max(maxLen(cs), maxLen(nm)), per = Math.max(1, Math.floor(80 / (w + 1)));
                for (i = 0; i < x.length; i += per) {
                    out.push(nm.slice(i, i + per).map(function (s) { return padL(s, w); }).join(' ') + ' ');
                    out.push(cs.slice(i, i + per).map(function (s) { return padL(s, w); }).join(' ') + ' ');
                }
                if (x.__table) out.unshift('');
                return out;
            }
            if (x.__levels) cs = x.map(function (v) { return v === null ? '<NA>' : chr(v); });
            var cw = maxLen(cs), lw = String(x.length).length + 2, n = Math.max(1, Math.floor((80 - lw) / (cw + 1))), text = !allNum(x) && !x.every(function (v) { return v === null || typeof v === 'boolean'; });
            for (i = 0; i < x.length; i += n)
                out.push(padL('[' + (i + 1) + ']', lw) + ' ' + cs.slice(i, i + n).map(function (s) { return text ? padR(s, cw) : padL(s, cw); }).join(' '));
            if (x.__levels) out.push('Levels: ' + x.__levels.join(' '));
            return out;
        }
        if (typeof x === 'function') return ['function'];
        return isAtom(x) ? lines([x]) : [chr(x, 7)];
    }
    R.show = function (x) { return x === undefined ? '' : lines(x).join('\n'); };

    // ------------------------------------------------------------------ operators
    function num(v) {
        if (typeof v === 'number') return v;
        if (v === null || v === undefined) return null;
        if (typeof v === 'boolean') return v ? 1 : 0;
        if (isDate(v)) return dayNumber(v);
        fail('non-numeric argument: "' + chr(v) + '" is text (use as.numeric() to calculate with it, or paste0() to join texts)');
    }
    // recycles two vectors; names come from the first one that has them
    function zip(a, b, f) {
        if (isAtom(a) && isAtom(b) && a !== undefined && b !== undefined) return f(a, b);
        if (isDf(a) || isDf(b)) fail('calculations need columns: use df$column');
        var x = A(a), y = A(b), n = x.length === 0 || y.length === 0 ? 0 : Math.max(x.length, y.length), out = [];
        for (var i = 0; i < n; i++) out.push(f(one(x[i % x.length]), one(y[i % y.length])));
        var nm = x.length === n && namesOf(a) || y.length === n && namesOf(b);
        return nm ? setNames(out, nm) : out;
    }
    function map1(a, f) {
        if (isAtom(a) && a !== undefined) return f(a);
        var x = A(a), out = [];
        for (var i = 0; i < x.length; i++) out.push(f(one(x[i])));
        var nm = namesOf(a);
        return nm ? setNames(out, nm) : out;
    }
    function arith(f) {
        return function (a, b) {
            if (typeof a === 'number' && typeof b === 'number') return f(a, b);
            return zip(a, b, function (x, y) { x = num(x); y = num(y); return x === null || y === null ? null : f(x, y); });
        };
    }
    var DAY = 86400000;
    function dayNumber(d) {
        if (!d.__date) return d.getTime() / 1000;
        return Math.round(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / DAY);
    }
    function dayDate(n) { var u = new Date(Math.floor(n) * DAY); return hide(new Date(u.getUTCFullYear(), u.getUTCMonth(), u.getUTCDate()), '__date', true); }
    function hasDate(x) { return isDate(x) || (isArr(x) && x.some(isDate)); }
    function shift(d, n) {
        if (isNA(d) || isNA(n)) return null;
        return d.__date ? dayDate(dayNumber(d) + n) : new Date(d.getTime() + n * 1000);
    }
    var plus = arith(function (x, y) { return x + y; }), minus = arith(function (x, y) { return x - y; });
    R.add = function (a, b) {
        if (hasDate(a)) return zip(a, b, function (x, y) { return shift(x, num(y)); });
        if (hasDate(b)) return zip(b, a, function (x, y) { return shift(x, num(y)); });
        return plus(a, b);
    };
    R.minus = function (a, b) {
        if (hasDate(a) && !hasDate(b)) return zip(a, b, function (x, y) { y = num(y); return shift(x, y === null ? null : -y); });
        if (hasDate(a)) return zip(a, b, function (x, y) { return isNA(x) || isNA(y) ? null : x.__date || y.__date ? dayNumber(dayOnly(x)) - dayNumber(dayOnly(y)) : (x.getTime() - y.getTime()) / DAY; });
        return minus(a, b);
    };
    R.mul = arith(function (x, y) { return x * y; });
    R.div = arith(function (x, y) { return x / y; });
    R.pow = arith(function (x, y) { return y === 0 || x === 1 ? 1 : Math.pow(x, y); });
    R.mod = arith(function (x, y) { if (y === 0) return NaN; var m = x % y; return m !== 0 && (m < 0) !== (y < 0) ? m + y : m; });
    R.idiv = arith(function (x, y) { return Math.floor(x / y); });
    R.neg = function (a) { return map1(a, function (x) { x = num(x); return x === null ? null : -x; }); };
    R.pos = function (a) { return map1(a, num); };
    function cmpKey(x, y) {      // text wins over numbers, as in R
        if (isDate(x) && typeof y === 'string') y = dayOnly(toDate(y));
        if (isDate(y) && typeof x === 'string') x = dayOnly(toDate(x));
        if (isDate(x) && isDate(y)) return [x.getTime(), y.getTime()];
        if (typeof x === 'string' || typeof y === 'string') return [chr(x), chr(y)];
        return [Number(x), Number(y)];
    }
    // text is ordered like in a dictionary: a, B, c
    function textCompare(a, b) {
        if (a === b) return 0;
        var x = a.toLowerCase(), y = b.toLowerCase();
        if (x !== y) return x < y ? -1 : 1;
        return a > b ? -1 : 1;                 // a before A
    }
    function compare(f) {
        return function (a, b) {
            if (typeof a === 'number' && typeof b === 'number' && a === a && b === b) return f(a < b ? -1 : a > b ? 1 : 0);
            return zip(a, b, function (x, y) {
                if (isNA(x) || isNA(y)) return null;
                var k = cmpKey(x, y);
                return f(typeof k[0] === 'string' ? textCompare(k[0], k[1]) : (k[0] < k[1] ? -1 : k[0] > k[1] ? 1 : 0));
            });
        };
    }
    R.eq = compare(function (c) { return c === 0; });
    R.ne = compare(function (c) { return c !== 0; });
    R.lt = compare(function (c) { return c < 0; });
    R.gt = compare(function (c) { return c > 0; });
    R.le = compare(function (c) { return c <= 0; });
    R.ge = compare(function (c) { return c >= 0; });
    function logic(v) {
        if (typeof v === 'boolean') return v;
        if (isNA(v)) return null;
        if (typeof v === 'number') return v !== 0;
        fail('TRUE or FALSE expected, not "' + chr(v) + '"');
    }
    R.and = function (a, b) { return zip(a, b, function (x, y) { x = logic(x); y = logic(y); return x === false || y === false ? false : x === null || y === null ? null : true; }); };
    R.or = function (a, b) { return zip(a, b, function (x, y) { x = logic(x); y = logic(y); return x === true || y === true ? true : x === null || y === null ? null : false; }); };
    R.not = function (a) { return map1(a, function (x) { x = logic(x); return x === null ? null : !x; }); };
    // the condition of if, while, && and ||
    R.test = function (x) {
        if (x === true || x === false) return x;
        if (isArr(x) || isSeq(x)) {
            if (x.length === 0) fail('argument is of length zero');
            if (x.length > 1) fail('the condition has length > 1 (use any() or all())');
            x = x[0];
        }
        if (x === undefined) fail('argument is of length zero');
        if (isNA(x)) fail('missing value where TRUE/FALSE needed (use is.na() to check for empty values)');
        if (typeof x === 'number') return x !== 0;
        if (typeof x === 'string') {
            if (/^(TRUE|true|T|True)$/.test(x)) return true;
            if (/^(FALSE|false|F|False)$/.test(x)) return false;
        }
        fail('argument is not interpretable as logical: "' + chr(x) + '"');
    };
    R.isin = function (a, b) {
        var set = {}, y = A(b);
        for (var i = 0; i < y.length; i++) set['$' + chr(one(y[i]))] = true;
        return map1(a, function (x) { return set['$' + chr(x)] === true; });
    };
    R.coalesce = function (a, b) { return isNA(a) || (isArr(a) && a.length === 0) ? b : a; };      // %||%
    R.colon = function (a, b) {                                                                      // a:b
        a = num(one(a)); b = num(one(b));
        if (a === null || b === null || a === undefined || b === undefined) fail('NA/NaN argument in a:b');
        var out = [], i;
        if (a <= b) for (i = a; i <= b + 1e-10; i++) out.push(i); else for (i = a; i >= b - 1e-10; i--) out.push(i);
        return out;
    };
    R.n = function (x) { x = num(one(R.as_numeric(x))); if (isNA(x)) fail('NA/NaN argument in a:b'); return x; };       // a bound of a loop
    R.dir = function (a, b) { return Number(a) <= Number(b) ? 1 : -1; };
    R.items = function (x) { return A(x); };
    R.v = function (x) { return isArr(x) && x.length === 1 && isAtom(x[0]) ? x[0] : x; };           // a value for a widget property

    // ------------------------------------------------------------------ reading: x$name, x[[i]], x[i], x[r, c]
    R.get = function (x, name) {
        if (x === null || x === undefined) return undefined;
        if (isArr(x)) {
            if (isDf(x)) {
                if (x.length && !hop.call(x[0], name) && colsOf(x).indexOf(name) < 0) return undefined;
                return oneAtom(x.map(function (r) { return r[name] === undefined ? null : r[name]; }));
            }
            if (x.__names) { var i = x.__names.indexOf(name); return i < 0 ? undefined : x[i]; }
            if (x.length === 0) return [];           // a column of an empty query
            if (x.length === 1 && !isAtom(x[0])) return R.get(x[0], name);
            fail('$' + name + ': this is a vector, not a list or a table');
        }
        if (isObj(x)) return hop.call(x, name) ? x[name] : undefined;
        if (typeof x !== 'object' && typeof x !== 'function') fail('$ operator is invalid for a single value ($' + name + ')');
        return x[name];
    };
    R.callm = function (x, name, args) {
        if (x === null || x === undefined) fail('cannot call $' + name + '(): the object is NULL');
        var f = x[name];
        if (typeof f !== 'function') {
            if (isDf(x) || isObj(x)) f = R.get(x, name);
            if (typeof f !== 'function') fail('$' + name + '() is not a function of this object');
        }
        return f.apply(x, args);
    };
    function pick(x, i) { return i >= 0 && i < x.length ? x[i] : null; }
    R.el = function (x, k) {                                    // x[[k]]
        k = one(k);
        if (x === undefined) return undefined;
        if (typeof k === 'string') {
            if (isDf(x) || isObj(x) || (isArr(x) && x.__names)) return R.get(x, k);
            if (isArr(x) && !x.length) return undefined;
            if (!isArr(x) && !isAtom(x)) return x[k];
            fail('subscript out of bounds: "' + k + '"');
        }
        if (isNA(k)) fail('subscript out of bounds');
        var a = A(x);
        if (hop.call(a, '__cols') && !a.__rowsOnly) return R.get(a, a.__cols[k - 1]);
        if (k < 1 || k > a.length) fail('subscript out of bounds (' + chr(k) + ' of ' + a.length + ')');
        return a[Math.floor(k) - 1];
    };
    R.at = R.el;
    R.key = R.el;
    // the positions (from 0) an index stands for; -1 = not there
    function positions(n, names, idx) {
        if (idx === undefined || idx === null) { var all = []; for (var q = 0; q < n; q++) all.push(q); return all; }
        var ix = A(idx), out = [], i;
        if (!ix.length) return out;
        if (typeof ix[0] === 'boolean' || (ix[0] === null && ix.some(function (v) { return typeof v === 'boolean'; }))) {
            var m = Math.max(n, ix.length);
            for (i = 0; i < m; i++) { var b = ix[i % ix.length]; if (b === true) out.push(i); else if (b === null) out.push(-1); }
            return out;
        }
        if (typeof ix[0] === 'string') { for (i = 0; i < ix.length; i++) out.push(names ? names.indexOf(ix[i]) : -1); return out; }
        if (ix.some(function (v) { return v < 0; })) {
            var drop = {};
            ix.forEach(function (v) { if (v > 0) fail("can't mix positive and negative subscripts"); drop[Math.floor(-v)] = true; });
            for (i = 0; i < n; i++) if (!drop[i + 1]) out.push(i);
            return out;
        }
        for (i = 0; i < ix.length; i++) { if (isNA(ix[i])) out.push(-1); else if (ix[i] >= 1) out.push(Math.floor(ix[i]) - 1); }
        return out;
    }
    R.sub1 = function (x, idx) {                                // x[idx]
        if (x === undefined) return undefined;
        if (isAtom(x)) { if (idx === 1) return x; x = [x]; }
        if (isObj(x)) {
            var ks = Object.keys(x), o = newObj();
            positions(ks.length, ks, idx).forEach(function (p) { if (p >= 0 && p < ks.length) o[ks[p]] = x[ks[p]]; });
            return o;
        }
        if (isSeq(x)) x = A(x);
        if (isDf(x) && hop.call(x, '__cols') || (isDf(x) && typeof A(idx)[0] === 'string')) return R.sub2(x, undefined, idx, false);
        if (!isArr(x)) fail('this object cannot be indexed with [ ]');
        if (typeof idx === 'number' && idx >= 1 && isAtom(pick(x, 0)) && !x.__names) return pick(x, Math.floor(idx) - 1);
        var pos = positions(x.length, x.__names, idx), out = pos.map(function (p) { return pick(x, p); });
        if (x.__names) setNames(out, pos.map(function (p) { return p >= 0 && p < x.length ? x.__names[p] : '<NA>'; }));
        if (x.__list) return asList(out);
        if (!out.length && x.length) return empty(out, typeof x[0] === 'number' ? 'numeric' : typeof x[0] === 'boolean' ? 'logical' : 'character');
        if (x.__table) return hide(out, '__table', true);
        return x.__names ? out : oneAtom(out);
    };
    R.at1 = R.sub1;
    R.cell = function (x, r, c) { return R.sub2(x, r, c); };
    R.sub2 = function (x, r, c, drop) {                         // x[r, c]
        if (!isArr(x)) { if (isObj(x)) x = [x]; else fail('x[row, column] needs a data frame'); }
        var cols = colsOf(x), at = positions(x.length, null, r), rows = at.map(function (p) { return p >= 0 && p < x.length ? x[p] : null; });
        if (c === undefined || c === null) {
            var keep = rows.map(function (o) { if (o) return o; var e = newObj(); cols.forEach(function (n) { e[n] = null; }); return e; });
            return keepRows(mkDf(keep, cols), x, at);
        }
        var cp = positions(cols.length, cols, c);
        cp.forEach(function (p, i) { if (p < 0 || p >= cols.length) fail('undefined columns selected' + (typeof A(c)[i] === 'string' ? ': ' + A(c)[i] : '')); });
        if (cp.length === 1 && drop !== false) return one(rows.map(function (o) { var v = o ? o[cols[cp[0]]] : null; return v === undefined ? null : v; }));
        var names = cp.map(function (p) { return cols[p]; });
        return keepRows(mkDf(rows.map(function (o) { var e = newObj(); names.forEach(function (n) { e[n] = o ? o[n] : null; }); return e; }), names), x, at);
    };

    // ------------------------------------------------------------------ writing (into a copy)
    function sameRows(a, from) { return from.__rows && from.__rows.length === a.length ? hide(a, '__rows', from.__rows.slice()) : a; }
    function setColumn(df, name, v) {
        var cols = colsOf(df).slice(), vals = A(v), n = df.length;
        if (v === undefined) {
            return mkDf(df.map(function (r) { var o = copyObj(r); delete o[name]; return o; }), cols.filter(function (c) { return c !== name; }));
        }
        if (!n && !cols.length) { n = vals.length; df = vals.map(function () { return newObj(); }); }
        else if (vals.length === 0 || (n % vals.length !== 0)) fail('replacement has ' + vals.length + ' rows, data has ' + n);
        if (cols.indexOf(name) < 0) cols.push(name);
        return sameRows(mkDf(df.map(function (r, i) { var o = copyObj(r); o[name] = vals[i % vals.length]; return o; }), cols), df);
    }
    R.setm = function (x, name, v) {                            // x$name <- v
        if (isArr(x)) {
            if (isDf(x)) return setColumn(x, name, v);
            if (!x.length || x.__names || x.__list) return R.setel(x, name, v);
            fail('$<-: this is a vector, not a list');
        }
        if (x === undefined || x === null || isObj(x)) {
            var o = x ? copyObj(x) : newObj();
            if (v === undefined) delete o[name]; else o[name] = v;
            return o;
        }
        if (typeof x !== 'object' && typeof x !== 'function') fail('invalid type for $ assignment ($' + name + ')');
        x[name] = R.v(v);
        return x;
    };
    R.setel = function (x, k, v) {                              // x[[k]] <- v
        k = one(k);
        if (typeof k === 'string') {
            if (isDf(x)) return setColumn(x, k, v);
            if (isArr(x) && x.length && !x.__list) {            // a vector with names
                var a = copyArr(x), nm = a.__names || a.map(function () { return ''; }), i = nm.indexOf(k);
                if (i < 0) { nm.push(k); a.push(v); } else a[i] = v;
                return setNames(a, nm);
            }
            if (isArr(x)) {
                var l = newObj();
                x.forEach(function (e, j) { l[x.__names ? x.__names[j] : String(j + 1)] = e; });
                if (v === undefined) delete l[k]; else l[k] = v;
                return l;
            }
            if (isAtom(x) && x !== undefined && x !== null) return setNames([x, v], ['', k]);
            return R.setm(x, k, v);
        }
        if (isNA(k) || k < 1) fail('subscript out of bounds');
        k = Math.floor(k);
        if (isObj(x)) {
            var ks = Object.keys(x);
            if (ks.length) { var ox = copyObj(x), kk = k <= ks.length ? ks[k - 1] : String(k); if (v === undefined) delete ox[kk]; else ox[kk] = v; return ox; }
            x = [];
        }
        if (isDf(x) && hop.call(x, '__cols') && !isObj(v)) return setColumn(x, x.__cols[k - 1], v);
        var c = isArr(x) ? copyArr(x) : A(x).slice();
        if (v === undefined) { if (k <= c.length) { c.splice(k - 1, 1); if (c.__names) c.__names.splice(k - 1, 1); } return c; }
        while (c.length < k - 1) { c.push(null); if (c.__names) c.__names.push(''); }
        if (c.__names && k > c.length) c.__names.push('');
        c[k - 1] = isAtom(v) ? v : (isArr(v) && v.length === 1 && isAtom(v[0]) ? v[0] : v);
        return c;
    };
    R.setn = R.setel;
    R.setk = R.setel;
    R.push = function (x, v) {                                  // x[[length(x) + 1]] <- v
        if (v === undefined) return x;
        if (isObj(x) && Object.keys(x).length) return R.setel(x, Object.keys(x).length + 1, v);
        var c = isArr(x) ? copyArr(x) : isObj(x) ? [] : A(x).slice();
        c.push(v);
        if (c.__names) c.__names.push('');
        return c;
    };
    R.seti = function (x, idx, v) {                             // x[idx] <- v
        if (typeof idx === 'number' && idx >= 1 && isAtom(v) && v !== undefined && !isObj(x)) return R.setel(x, idx, v);
        if (isObj(x) || (typeof idx === 'string' && (x === undefined || isArr(x)))) {
            if (typeof idx === 'string') return R.setel(x, idx, isArr(v) && v.length === 1 ? v[0] : v);
            var ks = Object.keys(x), o = copyObj(x), vals = isObj(v) ? A(v) : A(v);
            positions(ks.length, ks, idx).forEach(function (p, i) { if (v === undefined) delete o[ks[p]]; else o[p >= 0 ? ks[p] : A(idx)[i]] = vals[i % vals.length]; });
            return o;
        }
        if (isDf(x) && hop.call(x, '__cols')) return R.set2(x, undefined, idx, v);
        var c = isArr(x) ? copyArr(x) : A(x).slice(), vs = A(v), nm = c.__names, ix = A(idx);
        var pos = positions(c.length, nm, idx);
        if (pos.length && !vs.length) {
            if (v !== undefined) fail('replacement has length zero');
            var gone = {};
            pos.forEach(function (p) { gone[p] = true; });
            var left = c.filter(function (e, i) { return !gone[i]; });
            if (nm) setNames(left, nm.filter(function (e, i) { return !gone[i]; }));
            return c.__list ? asList(left) : left;
        }
        pos.forEach(function (p, i) {
            if (p < 0) { if (typeof ix[i] !== 'string') return; p = c.length; nm = nm || c.map(function () { return ''; }); nm.push(ix[i]); setNames(c, nm); }
            while (c.length < p) { c.push(null); if (nm && nm.length < c.length) nm.push(''); }
            c[p] = vs[i % vs.length];
            if (nm && nm.length < c.length) nm.push('');
        });
        return c;
    };
    R.set2 = function (x, r, c, v) {                            // x[r, c] <- v
        if (!isArr(x)) fail('x[row, column] <- needs a data frame');
        var cols = colsOf(x).slice(), rows = x.slice(), rp = positions(rows.length, null, r), names;
        if (c === undefined || c === null) names = cols;
        else if (typeof A(c)[0] === 'string') names = A(c);
        else names = positions(cols.length, cols, c).map(function (p) { return cols[p]; });
        var perRow = isObj(v) || isDf(v), vals = perRow ? null : A(v), k = 0;
        if (!perRow && !vals.length) fail('replacement has length zero');
        names.forEach(function (n) { if (cols.indexOf(n) < 0) cols.push(n); });
        rp.forEach(function (p) {
            while (rows.length <= p) { var e = newObj(); cols.forEach(function (n) { e[n] = null; }); rows.push(e); }
            rows[p] = copyObj(rows[p]);
        });
        names.forEach(function (n, j) {
            rp.forEach(function (p, i) {
                if (perRow) { var src = isObj(v) ? v : v[i % v.length], key = hop.call(src, n) ? n : Object.keys(src)[j]; rows[p][n] = src[key]; }
                else rows[p][n] = vals[k++ % vals.length];
            });
        });
        return sameRows(mkDf(rows, cols), x);
    };
    R.setn1 = R.setk1 = R.setel1 = R.seti;
    R.setcell = R.set2;
    R.names_set = function (x, n) {                             // names(x) <- n
        var ns = n === undefined ? undefined : A(n).map(function (s) { return chr(s); });
        if (isDf(x)) {
            var cols = colsOf(x);
            return mkDf(x.map(function (r) { var o = newObj(); cols.forEach(function (c, i) { o[ns[i]] = r[c]; }); return o; }), ns.slice());
        }
        if (isObj(x) || (isArr(x) && x.__list && ns)) { var o = newObj(); A(x).forEach(function (v, i) { o[ns ? ns[i] : String(i + 1)] = v; }); return o; }
        var a = A(x).slice();
        return ns ? setNames(a, ns) : a;
    };
    R.colnames_set = R.names_set;
    R.rownames_set = function (x) { return isArr(x) ? (function (c) { delete c.__rows; return c; })(copyArr(x)) : x; };   // rownames(rows) <- NULL

    // ------------------------------------------------------------------ calling functions by argument name
    // def('paste', '...,sep,collapse', f): f receives the arguments in this order, "..." as one array
    var specs = {};
    function def(name, formals, f) {
        var fs = formals === '' ? [] : formals.split(','), dots = fs.indexOf('...'), key = name.replace(/\./g, '_');
        specs[key] = { formals: fs, dots: dots, f: f };
        if (dots < 0) R[key] = f;
        else R[key] = function () {
            var a = Array.prototype.slice.call(arguments), args = a.slice(0, dots);
            while (args.length < dots) args.push(undefined);
            args.push(a.slice(dots));
            return f.apply(R, args);
        };
        hide(R[key], '__formals', fs);
    }
    function match(fs, vals, names) {
        var dots = fs.indexOf('...'), args = [], used = [], i, j, rest = [], restNames = [], any = false;
        for (i = 0; i < fs.length; i++) args.push(undefined);
        for (i = 0; i < vals.length; i++) if (names[i]) { j = fs.indexOf(names[i]); if (j >= 0 && j !== dots && !used[j]) { args[j] = vals[i]; used[j] = true; names[i] = null; } }
        for (i = 0; i < vals.length; i++) if (names[i])      // the start of a name is enough (before "...")
            for (j = 0; j < fs.length; j++) {
                if (j === dots) break;
                if (!used[j] && fs[j].indexOf(names[i]) === 0) { args[j] = vals[i]; used[j] = true; names[i] = null; break; }
            }
        j = 0;
        for (i = 0; i < vals.length; i++) {
            if (names[i] === null) continue;
            if (!names[i]) {
                while (j < fs.length && (used[j] || j === dots)) { if (j === dots) break; j++; }
                if (j < fs.length && j !== dots) { args[j] = vals[i]; used[j] = true; continue; }
            }
            if (dots < 0) fail('unused argument' + (names[i] ? ' (' + names[i] + ')' : ''));
            rest.push(vals[i]);
            restNames.push(names[i] || '');
            if (names[i]) any = true;
        }
        if (dots >= 0) { if (any) hide(rest, '__names', restNames); args[dots] = rest; }
        return args;
    }
    R.call = function (name, vals, names) {
        var s = specs[name];
        return s.f.apply(R, match(s.formals, vals, names.slice()));
    };
    // the same for functions of the app's own code
    R.formals = function (f, names) { hide(f, '__formals', names === '' ? [] : names.split(',')); };
    R.callf = function (f, vals, names) {
        if (typeof f !== 'function') fail('attempt to apply non-function');
        var fs = f.__formals;
        if (!fs) return f.apply(null, vals);
        var args = match(fs, vals, names.slice()), d = fs.indexOf('...');
        if (d >= 0) {                        // ... and what comes after it: see R.dots()
            passed = { names: args[d].__names, after: {} };
            for (var i = d + 1; i < fs.length; i++) passed.after[fs[i]] = args[i];
            args = args.slice(0, d).concat(args[d]);
        }
        return f.apply(null, args);
    };
    var passed = null;
    R.dots = function (args, from) {         // the "..." of a function
        var rest = Array.prototype.slice.call(args, from), p = passed;
        passed = null;
        if (p && p.names) hide(rest, '__names', p.names);
        return hide(rest, '__named', p ? p.after : {});
    };
    R.spread = function (f, vals, names) {   // f(a, ..., b): a name of null stands for "..."
        var v = [], n = [];
        vals.forEach(function (x, i) {
            if (names[i] !== null) { v.push(x); n.push(names[i]); return; }
            for (var k = 0; k < x.length; k++) { v.push(x[k]); n.push(x.__names ? x.__names[k] : ''); }
        });
        if (typeof f === 'string') return R.call(f, v, n);
        return n.join('') === '' && !f.__formals ? f.apply(null, v) : R.callf(f, v, n);
    };
    R.negate = function (f) { f = fun(f); return function () { return R.not(f.apply(null, arguments)); }; };
    function REnv() {}
    R.new_env = function () { return new REnv(); };
    var operators = { '+': 'add', '-': 'minus', '*': 'mul', '/': 'div', '^': 'pow', '%%': 'mod', '==': 'eq', '!=': 'ne', '<': 'lt', '>': 'gt', '<=': 'le', '>=': 'ge', '&': 'and', '|': 'or', '[[': 'el', '[': 'sub1', '$': 'get' };
    function fun(f) {
        if (typeof f === 'function') return f;
        if (typeof f === 'string' && operators[f]) return R[operators[f]];
        if (typeof f === 'string') { var n = f.replace(/\./g, '_'); if (typeof R[n] === 'function') return R[n]; if (typeof this[f] === 'function') return this[f]; }
        fail('not a function: ' + chr(f));
    }

    // ------------------------------------------------------------------ building values
    function combine(vals, names) {
        var out = [], nm = [], any = false, list = false;
        for (var i = 0; i < vals.length; i++) {
            var v = vals[i], outer = names ? names[i] : '';
            if (v === undefined) continue;
            if (isAtom(v) || (!isArr(v) && !isObj(v) && !isSeq(v))) { out.push(v); nm.push(outer); if (outer) any = true; if (!isAtom(v)) list = true; continue; }
            var inner = namesOf(v), a = A(v);
            if (isArr(v) && isDf(v)) { inner = null; list = true; }
            if ((isObj(v) || v.__list)) list = true;
            for (var k = 0; k < a.length; k++) {
                out.push(a[k]);
                var n = inner ? (outer ? outer + '.' + inner[k] : inner[k]) : (outer ? (a.length > 1 ? outer + (k + 1) : outer) : '');
                nm.push(n);
                if (n) any = true;
            }
        }
        if (list && any) { var o = newObj(); out.forEach(function (x, j) { o[nm[j] || String(j + 1)] = x; }); return o; }
        if (!list && out.some(function (x) { return typeof x === 'string'; })) out = out.map(function (x) { return x === null ? null : chr(x); });
        else if (!list && out.some(function (x) { return typeof x === 'number'; })) out = out.map(function (x) { return typeof x === 'boolean' ? (x ? 1 : 0) : x; });
        if (any) setNames(out, nm);
        return list ? asList(out) : out;
    }
    def('c', '...', function (d) { return d.length === 0 ? undefined : combine(d, d.__names); });
    R.combine = function () { return R.c.apply(R, arguments); };
    R.append1 = function (x, v) { return R.c(x, v); };           // x <- c(x, v)
    def('list', '...', function (d) {
        if (!d.__names) return asList(d.slice());
        var o = newObj();
        d.forEach(function (v, i) { o[d.__names[i] || String(i + 1)] = v; });
        return o;
    });
    def('data.frame', '...,stringsAsFactors,check.names', function (d) {
        var cols = [], data = [], n = 0;
        d.forEach(function (v, i) {
            var name = d.__names ? d.__names[i] : '';
            if (isDf(v) || isObj(v)) {
                (isDf(v) ? colsOf(v) : Object.keys(v)).forEach(function (c) { cols.push(c); data.push(isDf(v) ? R.get(v, c) : A(v[c])); });
            } else { cols.push(name || 'V' + (i + 1)); data.push(A(v)); }
        });
        data.forEach(function (a) { n = Math.max(n, a.length); });
        data.forEach(function (a, i) { if (n && (a.length === 0 || n % a.length)) fail('arguments imply differing number of rows: ' + n + ', ' + a.length + ' (' + cols[i] + ')'); });
        var rows = [];
        for (var r = 0; r < n; r++) { var o = newObj(); for (var c = 0; c < cols.length; c++) o[cols[c]] = data[c][r % data[c].length]; rows.push(o); }
        return mkDf(rows, cols);
    });
    def('as.data.frame', 'x', function (x) {
        if (isArr(x) && (isDf(x) || !x.length)) return x;
        if (isObj(x)) return R.call('data_frame', A(x), Object.keys(x));
        if (isArr(x) && x.__table) return mkDf(x.map(function (v, i) { var o = newObj(); o.Var1 = x.__names[i]; o.Freq = v; return o; }), ['Var1', 'Freq']);
        return R.call('data_frame', [x], ['x']);
    });
    function fill(n, v, type) { var a = []; for (var i = 0; i < (n || 0); i++) a.push(v); return n ? a : empty(a, type); }
    function empty(a, type) { return a.length || !type ? a : hide(a, '__empty', type + '(0)'); }
    def('vector', 'mode,length', function (mode, n) { return mode === 'list' ? asList(fill(n, undefined)) : fill(n, mode === 'character' ? '' : mode === 'numeric' || mode === 'integer' ? 0 : false); });
    def('numeric', 'length', function (n) { return fill(n, 0, 'numeric'); });
    def('integer', 'length', function (n) { return fill(n, 0, 'integer'); });
    def('character', 'length', function (n) { return fill(n, ''); });
    def('logical', 'length', function (n) { return fill(n, false, 'logical'); });
    def('seq_len', 'length.out', function (n) { var a = []; for (var i = 1; i <= num(one(n)); i++) a.push(i); return empty(a, 'integer'); });
    def('seq_along', 'along.with', function (x) { return R.seq_len(R.length(x)); });
    def('seq', 'from,to,by,length.out,along.with', function (from, to, by, len, along) {
        if (along !== undefined) return R.seq_along(along);
        if (hasDate(from)) {
            var ds = [], d = from, stepD = by === undefined ? 1 : by, m = /^(-?\d*)\s*(day|week|month|year)s?$/.exec(String(stepD)), q = 1, unit = 'day', k = 0;
            if (m) { q = m[1] === '' ? 1 : Number(m[1]); unit = m[2]; } else q = Number(stepD);
            for (;;) {
                d = unit === 'month' ? hide(new Date(from.getFullYear(), from.getMonth() + q * k, from.getDate()), '__date', true)
                    : unit === 'year' ? hide(new Date(from.getFullYear() + q * k, from.getMonth(), from.getDate()), '__date', true) : shift(from, q * k * (unit === 'week' ? 7 : 1));
                if (len !== undefined ? k >= len : (q > 0 ? d > to : d < to)) break;
                ds.push(d);
                k++;
            }
            return ds;
        }
        from = one(from); to = one(to); by = one(by); len = one(len);
        if (to === undefined && by === undefined && len === undefined) return isAtom(from) ? R.colon(1, from) : R.seq_along(from);
        if (len !== undefined) {
            if (by === undefined) {
                if (from === undefined) from = to === undefined ? 1 : to - len + 1;
                by = to === undefined || len < 2 ? 1 : (to - from) / (len - 1);
            } else if (from === undefined) from = to === undefined ? 1 : to - by * (len - 1);
            var s = [];
            for (var i = 0; i < len; i++) s.push(from + i * by);
            return s;
        }
        if (from === undefined) from = 1;
        if (to === undefined) to = 1;
        if (by === undefined) return R.colon(from, to);
        if (from === to) return [from];
        if (by === 0 || (to - from) / by < 0) fail("wrong sign in 'by' argument");
        var out = [], n = Math.floor((to - from) / by + 1e-10);
        for (var j = 0; j <= n; j++) out.push(from + j * by);
        return out;
    });
    def('rep', 'x,times,each,length.out', function (x, times, each, len) {
        var a = A(x), out = [], i, k;
        if (each !== undefined) { var e = []; a.forEach(function (v) { for (k = 0; k < each; k++) e.push(v); }); a = e; }
        if (len !== undefined) { for (i = 0; i < len; i++) out.push(a[i % a.length]); return out; }
        var t = times === undefined ? [1] : A(times);
        if (t.length > 1) a.forEach(function (v, j) { for (k = 0; k < t[j]; k++) out.push(v); });
        else for (k = 0; k < t[0]; k++) out = out.concat(a);
        return out;
    });
    def('rep_len', 'x,length.out', function (x, n) { return R.call('rep', [x, n], ['', 'length.out']); });
    def('append', 'x,values,after', function (x, v, after) {
        if (after === undefined) return R.c(x, v);
        return R.c(R.sub1(x, R.seq_len(after)), v, after >= R.length(x) ? undefined : R.sub1(x, R.colon(after + 1, R.length(x))));
    });

    // ------------------------------------------------------------------ size and names
    def('length', 'x', function (x) {
        if (x === undefined) return 0;
        if (isArr(x)) return hop.call(x, '__cols') ? x.__cols.length : x.length;
        if (isObj(x)) return Object.keys(x).length;
        if (isSeq(x)) return x.length;
        return 1;
    });
    def('nrow', 'x', function (x) { return x === undefined ? 0 : isArr(x) ? x.length : isObj(x) ? 1 : undefined; });
    def('ncol', 'x', function (x) { return isArr(x) ? colsOf(x).length : isObj(x) ? Object.keys(x).length : undefined; });
    def('NROW', 'x', function (x) { return A(x).length; });
    def('NCOL', 'x', function (x) { return isDf(x) ? colsOf(x).length : 1; });
    def('dim', 'x', function (x) { return isArr(x) && isDf(x) ? [x.length, colsOf(x).length] : undefined; });
    def('names', 'x', function (x) { return isDf(x) ? colsOf(x).slice() : namesOf(x); });
    def('colnames', 'x', function (x) { return isDf(x) ? colsOf(x).slice() : namesOf(x); });
    def('rownames', 'x', function (x) { return x.map(function (r, i) { return rowName(x, i); }); });
    def('setNames', 'object,nm', function (x, n) {
        if (isArr(x) && !x.length && !A(n).length) return new __Map();          // a list for names that come later
        return R.names_set(x, n);
    });
    def('unname', 'obj', function (x) { return isDf(x) ? x : A(x).slice(); });
    def('levels', 'x', function (x) { return x && x.__levels ? x.__levels.slice() : R.sort(R.unique(x)); });
    def('factor', 'x,levels,labels', function (x, levels, labels) {
        var from = (levels === undefined ? R.sort(R.unique(x)) : A(levels)).map(function (l) { return chr(l); }), to = labels === undefined ? from : A(labels).map(function (l) { return chr(l); });
        return hide(A(x).map(function (v) { var i = isNA(v) ? -1 : from.indexOf(chr(v)); return i < 0 ? null : to[i]; }), '__levels', to.filter(function (l, i) { return to.indexOf(l) === i; }));
    });
    def('as.factor', 'x', function (x) { return R.factor(x); });

    // ------------------------------------------------------------------ tests and conversions
    def('is.null', 'x', function (x) { return x === undefined || x === null; });
    def('is.na', 'x', function (x) { return x === undefined ? false : map1(x, function (v) { return isAtom(v) && isNA(v); }); });
    def('is.nan', 'x', function (x) { return map1(x, function (v) { return typeof v === 'number' && v !== v; }); });
    def('is.finite', 'x', function (x) { return map1(x, function (v) { return typeof v === 'number' && isFinite(v); }); });
    def('is.infinite', 'x', function (x) { return map1(x, function (v) { return v === Infinity || v === -Infinity; }); });
    function every(x, t) { if (x === undefined || isObj(x) || isDf(x)) return false; var a = A(x).filter(function (v) { return v !== null; }); return a.length > 0 && a.every(function (v) { return typeof v === t; }); }
    def('is.numeric', 'x', function (x) { return every(x, 'number'); });
    def('is.character', 'x', function (x) { return every(x, 'string'); });
    def('is.logical', 'x', function (x) { return x === null || every(x, 'boolean'); });
    def('is.function', 'x', function (x) { return typeof x === 'function'; });
    def('is.list', 'x', function (x) { return isObj(x) || (isArr(x) && (!!x.__list || isDf(x) || x.some(function (v) { return !isAtom(v); }))); });
    def('is.vector', 'x', function (x) { return x !== undefined && !isDf(x); });
    def('is.data.frame', 'x', function (x) { return isDf(x); });
    def('isTRUE', 'x', function (x) { return one(x) === true; });
    def('isFALSE', 'x', function (x) { return one(x) === false; });
    def('as.character', 'x', function (x) { return x === undefined ? [] : map1(x, function (v) { return v === null ? null : chr(v); }); });
    function toNum(v) {
        if (typeof v === 'number' || v === null) return v;
        if (typeof v !== 'string') return num(v);
        var s = v.trim();
        if (/^[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?$/.test(s) || /^[-+]?0[xX][0-9a-fA-F]+$/.test(s)) return Number(s);
        if (/^[-+]?Inf(inity)?$/i.test(s)) return s.charAt(0) === '-' ? -Infinity : Infinity;
        return s === 'NaN' ? NaN : null;
    }
    function parseNum(v) { var n = toNum(v); if (n === null && v !== null) signal('NAs introduced by coercion'); return n; }
    def('as.numeric', 'x', function (x) { return x === undefined ? [] : map1(x, parseNum); });
    def('as.double', 'x', function (x) { return R.as_numeric(x); });
    def('as.integer', 'x', function (x) { return x === undefined ? [] : x && x.__levels ? x.map(function (v) { return v === null ? null : x.__levels.indexOf(v) + 1; }) : map1(x, function (v) { v = parseNum(v); return isNA(v) ? null : __int(v); }); });
    def('as.logical', 'x', function (x) {
        return map1(x, function (v) { return typeof v === 'string' ? (/^(TRUE|true|T|True)$/.test(v) ? true : /^(FALSE|false|F|False)$/.test(v) ? false : null) : logic(v); });
    });
    def('as.vector', 'x', function (x) { return isAtom(x) ? x : A(x).slice(); });
    def('as.list', 'x', function (x) { return isObj(x) ? x : isDf(x) ? (function () { var o = newObj(); colsOf(x).forEach(function (c) { o[c] = R.get(x, c); }); return o; })() :
        x.__names ? (function () { var o = newObj(); x.__names.forEach(function (n, i) { o[n] = x[i]; }); return o; })() : asList(A(x).slice()); });
    def('unlist', 'x,use.names', function (x, use) {
        function flat(v) { return isAtom(v) ? v : isDf(v) ? flat(R.as_list(v)) : combine(A(v).map(flat), namesOf(v)); }
        var r = flat(x);
        if (isArr(r)) { delete r.__list; if (use === false) delete r.__names; }
        return r;
    });
    def('class', 'x', function (x) {
        if (x === undefined) return 'NULL';
        if (x && x.__class) return x.__class;
        if (x instanceof Error) return x.__warning ? 'simpleWarning' : 'simpleError';
        if (isDf(x)) return 'data.frame';
        if (isArr(x) && x.__levels) return 'factor';
        if (isArr(x) && x.__list) return 'list';
        if (hasDate(x)) return A(x)[0].__date ? 'Date' : 'POSIXct';
        if (typeof x === 'function') return 'function';
        if (R.is_list(x)) return 'list';
        return every(x, 'string') ? 'character' : every(x, 'boolean') || x === null ? 'logical' : every(x, 'number') ? 'numeric' : typeof x;
    });
    def('inherits', 'x,what', function (x, what) { return !!(x && x.__class && x.__class === what) || R.class(x) === what || (what === 'error' && x instanceof Error); });
    def('identical', 'x,y', function (x, y) {
        function same(a, b) {
            if (isAtom(a) && isAtom(b)) return a === b || (isDate(a) && isDate(b) && a.getTime() === b.getTime()) || (a !== a && b !== b && typeof a === typeof b);
            if (isAtom(a) || isAtom(b)) { a = A(a); b = A(b); }
            var na = namesOf(a), nb = namesOf(b), va = A(a), vb = A(b);
            if (va.length !== vb.length || (na || []).join('\n') !== (nb || []).join('\n')) return false;
            return va.every(function (v, i) { return same(v, vb[i]); });
        }
        return same(x, y);
    });
    def('nlevels', 'x', function (x) { return R.unique(x).length; });

    // ------------------------------------------------------------------ numbers
    function math(name, f) { def(name, 'x', function (x) { return map1(x, function (v) { v = num(v); return v === null ? null : f(v); }); }); }
    math('abs', Math.abs); math('sqrt', Math.sqrt); math('exp', Math.exp); math('floor', Math.floor); math('ceiling', Math.ceil);
    math('trunc', function (v) { return v < 0 ? Math.ceil(v) : Math.floor(v); });
    math('sin', Math.sin); math('cos', Math.cos); math('tan', Math.tan); math('atan', Math.atan); math('asin', Math.asin); math('acos', Math.acos);
    math('sign', function (v) { return v > 0 ? 1 : v < 0 ? -1 : 0; });
    math('log10', function (v) { var r = Math.log(v) / Math.LN10, q = Math.round(r); return Math.abs(r - q) < 1e-14 * Math.max(1, Math.abs(r)) * 4 ? q : r; });
    math('log2', function (v) { var r = Math.log(v) / Math.LN2, q = Math.round(r); return Math.abs(r - q) < 1e-14 * Math.max(1, Math.abs(r)) * 4 ? q : r; });
    math('log1p', function (v) { return Math.abs(v) < 1e-5 ? v - v * v / 2 + v * v * v / 3 : Math.log(1 + v); });
    math('factorial', function (v) { var r = 1; for (var i = 2; i <= v; i++) r *= i; return r; });
    def('log', 'x,base', function (x, base) { return map1(x, function (v) { v = num(v); return v === null ? null : base === undefined ? Math.log(v) : Math.log(v) / Math.log(base); }); });
    def('choose', 'n,k', function (n, k) { var r = 1; for (var i = 1; i <= k; i++) r = r * (n - k + i) / i; return Math.round(r); });
    function round(v, d) {                   // ties go to the even digit: round(2.5) is 2
        if (!isFinite(v)) return v;
        if (d > 15) return v;
        var p = Math.pow(10, d), x = v * p;
        if (d === 0) { var f = Math.floor(x), diff = x - f; return diff < 0.5 ? f : diff > 0.5 ? f + 1 : (f % 2 === 0 ? f : f + 1); }
        if (d < 0) return round(v / Math.pow(10, -d), 0) * Math.pow(10, -d);
        // the nearer of the two neighbours; the even one when both are as near
        var lo = Math.floor(x) / p, hi = Math.ceil(x) / p, dl = v - lo, dh = hi - v;
        if (dl < dh) return lo;
        if (dh < dl) return hi;
        return Math.floor(x) % 2 === 0 ? lo : hi;
    }
    def('round', 'x,digits', function (x, d) { d = one(d) || 0; return map1(x, function (v) { v = num(v); return v === null ? null : round(v, d); }); });
    def('signif', 'x,digits', function (x, d) { return map1(x, function (v) { v = num(v); return isNA(v) || v === 0 ? v : Number(v.toPrecision(d === undefined ? 6 : d)); }); });

    function nums(d, rm) {                   // all numbers of the arguments; null when one is NA
        var out = [], na = false;
        (function walk(a) {
            for (var i = 0; i < a.length; i++) {
                var v = a[i];
                if (!isAtom(v)) { walk(isDf(v) ? A(R.unlist(v)) : A(v)); continue; }
                if (v === undefined) continue;
                v = num(v);
                if (isNA(v)) { if (!R_true(rm)) na = true; continue; }
                out.push(v);
            }
        })(d);
        return na ? null : out;
    }
    function R_true(x) { return one(x) === true; }
    function stat(name, f) { def(name, 'x,na.rm', function (x, rm) { var a = nums([x], rm); return a === null ? null : f(a); }); }
    function sum(a) { var s = 0, c = 0; for (var i = 0; i < a.length; i++) { var y = a[i] - c, t = s + y; c = isFinite(t) ? (t - s) - y : 0; s = t; } return s; }
    function mean(a) { return a.length ? sum(a) / a.length : NaN; }
    function variance(a) { if (a.length < 2) return null; var m = mean(a); return sum(a.map(function (v) { return (v - m) * (v - m); })) / (a.length - 1); }
    function sorted(a) { return a.slice().sort(function (x, y) { return x - y; }); }
    function quant(s, p) { if (!s.length) return null; var h = (s.length - 1) * p, lo = Math.floor(h + 4 * 2.220446e-16), f = h - lo; if (Math.abs(f) < 1e-12) f = 0; return f === 0 ? s[lo] : s[lo] + f * (s[Math.min(lo + 1, s.length - 1)] - s[lo]); }
    def('sum', '...,na.rm', function (d, rm) { var a = nums(d, rm); return a === null ? null : sum(a); });
    def('prod', '...,na.rm', function (d, rm) { var a = nums(d, rm); return a === null ? null : a.reduce(function (x, y) { return x * y; }, 1); });
    def('mean', 'x,na.rm', function (x, rm) { if (hasDate(x)) return dayDate(mean(A(x).map(dayNumber))); var a = nums([x], rm); return a === null ? null : mean(a); });
    stat('median', function (a) { return quant(sorted(a), 0.5); });
    stat('var', variance);
    stat('sd', function (a) { var v = variance(a); return v === null ? null : Math.sqrt(v); });
    stat('IQR', function (a) { var s = sorted(a); return quant(s, 0.75) - quant(s, 0.25); });
    def('quantile', 'x,probs,na.rm,names', function (x, p, rm, names) {
        var a = nums([x], rm);
        if (a === null) fail("missing values and NaN's not allowed if 'na.rm' is FALSE");
        var s = sorted(a), ps = p === undefined ? [0, 0.25, 0.5, 0.75, 1] : A(p), out = ps.map(function (q) { return quant(s, q); });
        return names === false ? out : setNames(out, ps.map(function (q) { return numText(q * 100, 7) + '%'; }));
    });
    def('fivenum', 'x', function (x) {
        var s = sorted(nums([x], true)), n = s.length, n4 = Math.floor((n + 3) / 2) / 2;
        return [1, n4, (n + 1) / 2, n + 1 - n4, n].map(function (d) { return 0.5 * (s[Math.floor(d) - 1] + s[Math.ceil(d) - 1]); });
    });
    // summary(): one vector with names, or a list with one summary per column (printed as a table)
    var QUARTILES = ['Min.', '1st Qu.', 'Median', 'Mean', '3rd Qu.', 'Max.'];
    function counts(values, keys) { return keys.map(function (k) { return values.filter(function (v) { return v !== null && v !== undefined && chr(v) === k; }).length; }); }
    function summaryOf(x) {
        var all = A(x), a = all.filter(function (v) { return !isNA(v); }), miss = all.length - a.length, out, names;
        if (x && x.__levels) { names = x.__levels.slice(); out = counts(all, names); }
        else if (a.length && a.every(function (v) { return typeof v === 'boolean'; })) {
            names = ['FALSE', 'TRUE'].filter(function (k) { return counts(a, [k])[0] > 0; });
            out = ['logical'].concat(counts(a, names));
            names.unshift('Mode');
        }
        else if (a.some(function (v) { return typeof v === 'string'; })) return hide(setNames([all.length, 'character', 'character'], ['Length', 'Class', 'Mode']), '__summary', true);
        else {
            var dates = a.length > 0 && a.every(isDate), s = sorted(dates ? a.map(dayNumber) : a.map(num));
            out = s.length ? [s[0], quant(s, 0.25), quant(s, 0.5), mean(s), quant(s, 0.75), s[s.length - 1]] : [null, null, null, NaN, null, null];
            if (dates) out = out.map(dayDate);
            names = QUARTILES.slice();
        }
        if (miss) { out.push(miss); names.push("NA's"); }
        return hide(setNames(out, names), '__summary', true);
    }
    // the values with four digits, the number of missing values without decimals
    function summaryCells(s) {
        var nas = s.__names[s.length - 1] === "NA's", v = nas ? s.slice(0, -1) : s.slice(), t = v.some(isDate) || !allNum(v) ? v.map(function (e) { return chr(e); }) : numColumn(v, 4);
        return nas ? t.concat([chr(s[s.length - 1])]) : t;
    }
    function summaryTable(o) {
        var cols = Object.keys(o).map(function (c) {
            var s = o[c], cs = summaryCells(s), nas = s.__names[s.length - 1] === "NA's", nw = maxLen(s.__names), w = maxLen(cs), left = !allNum(s);
            var body = cs.map(function (t, i) { return padR(s.__names[i], nw) + ':' + (left || (nas && i === cs.length - 1) ? padR(t, w) : padL(t, w)) + '  '; });
            var title = spaces(Math.max(0, Math.floor(nw - c.length / 2))) + c;
            return { w: Math.max(title.length, maxLen(body)), title: title, body: body };
        });
        var out = [], from = 0, rows = Math.max.apply(null, cols.map(function (c) { return c.body.length; }));
        while (from < cols.length) {
            var to = from, w = 0;
            while (to < cols.length && (to === from || w + cols[to].w + 1 <= 80)) w += cols[to++].w + 1;
            var part = cols.slice(from, to);
            out.push(part.map(function (c) { return ' ' + padR(c.title, c.w); }).join(''));
            for (var i = 0; i < rows; i++) out.push(part.map(function (c) { return ' ' + padR(c.body[i] || '', c.w); }).join(''));
            from = to;
        }
        return out;
    }
    def('summary', 'object', function (x) {
        if (!isDf(x)) return summaryOf(x);
        var o = newObj();
        colsOf(x).forEach(function (c) { o[c] = summaryOf(R.get(x, c)); });
        return hide(o, '__summary', true);
    });
    def('cor', 'x,y', function (x, y) {
        var a = nums([x]), b = nums([y]);
        if (a === null || b === null) return null;
        if (a.length !== b.length) fail('incompatible dimensions');
        var ma = mean(a), mb = mean(b), sab = 0, sa = 0, sb = 0;
        for (var i = 0; i < a.length; i++) { sab += (a[i] - ma) * (b[i] - mb); sa += (a[i] - ma) * (a[i] - ma); sb += (b[i] - mb) * (b[i] - mb); }
        return sa === 0 || sb === 0 ? null : sab / Math.sqrt(sa * sb);
    });
    function extreme(sign) {
        return function (d, rm) {
            var a = [], na = false;
            d.forEach(function (v) { A(isAtom(v) ? v : R.unlist(v)).forEach(function (e) { if (isNA(e)) { if (!R_true(rm)) na = true; } else a.push(e); }); });
            if (na) return null;
            if (!a.length) return -sign * Infinity;
            return a.reduce(function (x, y) { var k = cmpKey(x, y), c = typeof k[0] === 'string' ? textCompare(k[0], k[1]) : k[0] - k[1]; return c * sign >= 0 ? x : y; });
        };
    }
    var maxOf = extreme(1), minOf = extreme(-1);
    def('max', '...,na.rm', function (d, rm) { var m = maxOf(d, rm); return typeof m === 'boolean' ? Number(m) : m; });
    def('min', '...,na.rm', function (d, rm) { var m = minOf(d, rm); return typeof m === 'boolean' ? Number(m) : m; });
    def('range', '...,na.rm', function (d, rm) { return [minOf(d, rm), maxOf(d, rm)]; });
    function parallel(f) { return function (d, rm) { return d.reduce(function (a, b) { return zip(a, b, function (x, y) { return isNA(x) || isNA(y) ? (R_true(rm) ? (isNA(x) ? y : x) : null) : f(num(x), num(y)); }); }); }; }
    def('pmax', '...,na.rm', parallel(Math.max));
    def('pmin', '...,na.rm', parallel(Math.min));
    function running(f) { return function (x) { var acc, na = false, first = true; return map1(x, function (v) { v = num(v); if (na || isNA(v)) { na = true; return null; } acc = first ? v : f(acc, v); first = false; return acc; }); }; }
    def('cumsum', 'x', running(function (a, b) { return a + b; }));
    def('cumprod', 'x', running(function (a, b) { return a * b; }));
    def('cummax', 'x', running(Math.max));
    def('cummin', 'x', running(Math.min));
    def('diff', 'x,lag', function (x, lag) { var a = A(x), out = [], l = lag || 1; for (var i = l; i < a.length; i++) out.push(R.minus(a[i], a[i - l])); return out; });
    function columns(f) {
        return function (x, rm) {
            var cols = colsOf(x);
            return setNames(cols.map(function (c) { var a = nums([R.get(x, c)], rm); return a === null ? null : f(a); }), cols.slice());
        };
    }
    def('colSums', 'x,na.rm', columns(sum));
    def('colMeans', 'x,na.rm', columns(mean));
    def('rowSums', 'x,na.rm', function (x, rm) { return x.map(function (r) { var a = nums([r], rm); return a === null ? null : sum(a); }); });
    def('rowMeans', 'x,na.rm', function (x, rm) { return x.map(function (r) { var a = nums([r], rm); return a === null ? null : mean(a); }); });
    // random numbers: set.seed() makes them repeatable (the numbers differ from those of the R program)
    var seed = null;
    function rnd() { if (seed === null) return Math.random(); seed = (seed * 16807) % 2147483647; return (seed - 1) / 2147483646; }
    def('set.seed', 'seed', function (s) { seed = Math.abs(Math.floor(num(s))) % 2147483646 + 1; for (var i = 0; i < 5; i++) rnd(); });
    function many(n, f) { var a = []; for (var i = 0; i < n; i++) a.push(f(i)); return one(a); }
    def('runif', 'n,min,max', function (n, a, b) { a = a === undefined ? 0 : a; b = b === undefined ? 1 : b; return many(n, function () { return a + rnd() * (b - a); }); });
    def('rnorm', 'n,mean,sd', function (n, m, s) { return many(n, function () { var u = 0; while (u === 0) u = rnd(); return (m || 0) + (s === undefined ? 1 : s) * Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * rnd()); }); });
    def('sample', 'x,size,replace,prob', function (x, size, replace) {
        var pool = typeof x === 'number' && x >= 1 ? R.seq_len(x) : A(x).slice(), n = size === undefined ? pool.length : size;
        if (!R_true(replace) && n > pool.length) fail("cannot take a sample larger than the population when 'replace = FALSE'");
        return many(n, function () { var i = Math.floor(rnd() * pool.length); return R_true(replace) ? pool[i] : pool.splice(i, 1)[0]; });
    });

    // ------------------------------------------------------------------ vectors
    function cmpVal(a, b) { var k = cmpKey(a, b); return typeof k[0] === 'string' ? textCompare(k[0], k[1]) : k[0] < k[1] ? -1 : k[0] > k[1] ? 1 : 0; }
    function orderOf(keys, dec) {
        var n = keys.length ? keys[0].length : 0, idx = [], i;
        for (i = 0; i < n; i++) idx.push(i);
        return idx.sort(function (a, b) {
            for (var k = 0; k < keys.length; k++) {
                var x = keys[k][a], y = keys[k][b], nx = isNA(x), ny = isNA(y);
                if (nx || ny) { if (nx && ny) continue; return nx ? 1 : -1; }
                var c = cmpVal(x, y);
                if (c) return dec[k % dec.length] ? -c : c;
            }
            return a - b;
        });
    }
    def('order', '...,decreasing', function (d, dec) { return orderOf(d.map(A), dec === undefined ? [false] : A(dec)).map(function (i) { return i + 1; }); });
    def('sort', 'x,decreasing', function (x, dec) {
        var a = A(x), nm = namesOf(x), o = orderOf([a], [R_true(dec)]).filter(function (i) { return !isNA(a[i]); }), out = o.map(function (i) { return a[i]; });
        if (nm) setNames(out, o.map(function (i) { return nm[i]; }));
        if (x && x.__table) hide(out, '__table', true);
        return out;
    });
    def('rev', 'x', function (x) {
        if (x === undefined) return undefined;
        if (isObj(x)) { var o = newObj(); Object.keys(x).reverse().forEach(function (k) { o[k] = x[k]; }); return o; }
        var a = isAtom(x) ? A(x) : copyArr(A(x));
        a = copyArr(a); a.reverse();
        if (a.__names) a.__names.reverse();
        return a;
    });
    function keyOf(v) { return isAtom(v) ? typeof v + ':' + chr(v) : JSON.stringify(v); }
    def('duplicated', 'x', function (x) { var seen = {}; return A(x).map(function (v) { var k = '$' + keyOf(v), d = seen[k] === true; seen[k] = true; return d; }); });
    def('unique', 'x', function (x) { var d = R.duplicated(x), out = A(x).filter(function (v, i) { return !d[i]; }); return isDf(x) ? keepRows(mkDf(out, colsOf(x)), x, R.which(d.map(function (v) { return !v; })).map(function (i) { return i - 1; })) : out; });
    def('which', 'x', function (x) {
        var out = [], nm = namesOf(x), n = [];
        A(x).forEach(function (v, i) { if (v === true) { out.push(i + 1); if (nm) n.push(nm[i]); } });
        return nm ? setNames(out, n) : out;
    });
    function whichExt(sign) { return function (x) { var b = -1, nm = namesOf(x), a = A(x); a.forEach(function (v, i) { if (!isNA(v) && (b < 0 || (num(v) - num(a[b])) * sign > 0)) b = i; }); return b < 0 ? [] : nm ? setNames([b + 1], [nm[b]]) : b + 1; }; }
    def('which.max', 'x', whichExt(1));
    def('which.min', 'x', whichExt(-1));
    function quantifier(stop) {
        return function (d, rm) {
            var na = false, hit = false;
            d.forEach(function (x) { A(x).forEach(function (v) { v = logic(v); if (v === null) na = true; else if (v === stop) hit = true; }); });
            return hit ? stop : na && !R_true(rm) ? null : !stop;
        };
    }
    def('any', '...,na.rm', quantifier(true));
    def('all', '...,na.rm', quantifier(false));
    def('xor', 'x,y', function (x, y) { return zip(x, y, function (a, b) { return logic(a) !== logic(b); }); });
    function firstN(sign) {
        return function (x, n) {
            n = n === undefined ? 6 : one(n);
            var df = isDf(x), len = df ? x.length : R.length(x), k = n < 0 ? Math.max(0, len + n) : Math.min(n, len), from = sign > 0 ? 0 : len - k, ix = [];
            for (var i = 0; i < k; i++) ix.push(from + i + 1);
            if (!df) return isAtom(x) ? (k ? x : []) : R.sub1(x, ix);
            return R.sub2(x, ix, undefined);
        };
    }
    def('head', 'x,n', firstN(1));
    def('tail', 'x,n', firstN(-1));
    def('match', 'x,table', function (x, t) { var ks = A(t).map(function (v) { return chr(v); }); return map1(x, function (v) { var i = ks.indexOf(chr(v)); return i < 0 ? null : i + 1; }); });
    def('match.arg', 'arg,choices', function (x, choices) {
        var a = A(x), c = choices === undefined ? a : A(choices);
        if (!a.length) return c[0];
        if (choices !== undefined && c.indexOf(a[0]) < 0) fail("'arg' should be one of " + c.map(quoted).join(', '));
        return a[0];
    });
    def('is.element', 'el,table', function (a, b) { return R.isin(a, b); });
    def('rank', 'x', function (x) {      // equal values share the mean of their places
        var a = A(x), o = orderOf([a], [false]), out = [];
        for (var i = 0; i < o.length;) {
            var j = i;
            while (j + 1 < o.length && cmpVal(a[o[j + 1]], a[o[i]]) === 0) j++;
            for (var k = i; k <= j; k++) out[o[k]] = (i + j) / 2 + 1;
            i = j + 1;
        }
        return out;
    });
    def('findInterval', 'x,vec', function (x, v) { var b = A(v); return map1(x, function (e) { return b.filter(function (l) { return l <= e; }).length; }); });
    def('bitwAnd', 'a,b', function (a, b) { return zip(a, b, function (x, y) { return x & y; }); });
    def('bitwOr', 'a,b', function (a, b) { return zip(a, b, function (x, y) { return x | y; }); });
    def('bitwXor', 'a,b', function (a, b) { return zip(a, b, function (x, y) { return x ^ y; }); });
    def('union', 'x,y', function (x, y) { return R.unique(R.c(R.unname(x), R.unname(y))); });
    def('intersect', 'x,y', function (x, y) { return R.unique(x).filter(function (v) { return R.isin(v, y); }); });
    def('setdiff', 'x,y', function (x, y) { return R.unique(x).filter(function (v) { return !R.isin(v, y); }); });
    def('ifelse', 'test,yes,no', function (t, y, n) {
        var ay = A(y), an = A(n), i = 0, f = function (v) { v = logic(v); var r = v === null ? null : v ? ay[i % ay.length] : an[i % an.length]; i++; return r; };
        return map1(t, f);
    });
    def('na.omit', 'object', function (x) {
        if (isDf(x)) return mkDf(x.filter(function (r) { return Object.keys(r).every(function (k) { return !isNA(r[k]); }); }), colsOf(x));
        return A(x).filter(function (v) { return !isNA(v); });
    });
    def('complete.cases', 'x', function (x) { return x.map(function (r) { return Object.keys(r).every(function (k) { return !isNA(r[k]); }); }); });
    def('cut', 'x,breaks,labels,right,include.lowest', function (x, br, labels, right, low) {
        var b = sorted(A(br)), r = right !== false, names = [];
        for (var q = 0; q + 1 < b.length; q++) names.push(labels === undefined ? (r ? '(' : '[') + numText(b[q], 3) + ',' + numText(b[q + 1], 3) + (r ? ']' : ')') : labels === false ? q + 1 : chr(A(labels)[q]));
        var out = A(x).map(function (v) {
            if (isNA(v)) return null;
            for (var i = 0; i + 1 < b.length; i++) {
                var inside = r ? v > b[i] && v <= b[i + 1] : v >= b[i] && v < b[i + 1];
                if (!inside && R_true(low) && (r ? i === 0 && v === b[0] : i + 2 === b.length && v === b[i + 1])) inside = true;
                if (inside) return names[i];
            }
            return null;
        });
        return labels === false ? one(out) : hide(out, '__levels', names);
    });

    // ------------------------------------------------------------------ functions over lists and groups
    function simplify(vals, names) {
        if (!vals.length) return asList([]);
        if (!vals.every(function (v) { return v !== undefined && (isAtom(v) || (isArr(v) && v.length === 1 && isAtom(v[0]))); })) return toList(vals, names);
        var out = vals.map(one);
        if (out.some(function (x) { return typeof x === 'string'; })) out = out.map(function (x) { return x === null ? null : chr(x); });
        return names ? setNames(out, names) : out;
    }
    function toList(vals, names) {
        if (!names) return asList(vals);
        var o = newObj();
        vals.forEach(function (v, i) { o[names[i]] = v === undefined ? null : v; });
        return o;
    }
    // sapply over a data frame goes through its columns; over the rows of a query ("list of rows") through the rows
    function each(x, f, extra) {
        f = fun(f);
        var src = isDf(x) && hop.call(x, '__cols') ? R.as_list(x) : x;
        return { vals: A(src).map(function (v) { return f.apply(null, [v].concat(extra || [])); }), names: isDf(src) ? undefined : namesOf(src), src: src };
    }
    def('lapply', 'X,FUN,...', function (x, f, d) { var r = each(x, f, d); return toList(r.vals, r.names); });
    def('sapply', 'X,FUN,...,USE.NAMES,simplify', function (x, f, d, use) {
        var r = each(x, f, d), n = r.names;
        if (!n && use !== false && every(x, 'string')) n = A(x).map(function (v) { return chr(v); });
        return simplify(r.vals, use === false ? undefined : n);
    });
    def('vapply', 'X,FUN,FUN.VALUE,...,USE.NAMES', function (x, f, v, d, use) { return R.call('sapply', [x, f, use].concat(d), ['', '', 'USE.NAMES'].concat(d.map(function () { return ''; }))); });
    function mapped(f, d) {
        f = fun(f);
        var n = 0, out = [], ls = d.map(A);
        ls.forEach(function (a) { n = Math.max(n, a.length); });
        for (var i = 0; i < n; i++) out.push(f.apply(null, ls.map(function (a) { return a[i % a.length]; })));
        return { vals: out, names: d.length ? namesOf(d[0]) || (every(d[0], 'string') ? A(d[0]) : undefined) : undefined };
    }
    def('Map', 'f,...', function (f, d) { var r = mapped(f, d); return toList(r.vals, r.names); });
    def('mapply', 'FUN,...', function (f, d) { var r = mapped(f, d); return simplify(r.vals, r.names); });
    def('Filter', 'f,x', function (f, x) { f = fun(f); return R.sub1(x, A(x).map(function (v) { return R.test(f(v)); })); });
    def('Reduce', 'f,x,init,accumulate', function (f, x, init, acc) {
        f = fun(f);
        var a = A(x), i = 0, r = init, steps = [];
        if (r === undefined) { if (!a.length) return undefined; r = a[0]; i = 1; }
        steps.push(r);
        for (; i < a.length; i++) { r = f(r, a[i]); steps.push(r); }
        return R_true(acc) ? steps : r;
    });
    def('do.call', 'what,args', function (f, args) {
        var vals = A(args), n = namesOf(args);
        if (typeof f === 'string' && specs[f.replace(/\./g, '_')]) f = R[f.replace(/\./g, '_')];
        for (var k in specs) if (R[k] === f) return R.call(k, vals, n || vals.map(function () { return ''; }));
        return n ? R.callf(fun(f), vals, n) : fun(f).apply(null, vals);
    });
    function groups(g) {
        var keys = {}, order = [];
        A(g).forEach(function (v, i) { if (isNA(v)) return; var k = chr(v); if (!hop.call(keys, '$' + k)) { keys['$' + k] = { v: v, idx: [] }; order.push(keys['$' + k]); } keys['$' + k].idx.push(i); });
        order.sort(function (a, b) { return cmpVal(a.v, b.v); });
        return order;
    }
    def('tapply', 'X,INDEX,FUN,...', function (x, g, f, d) {
        f = fun(f);
        var a = A(x), gs = groups(g);
        return simplify(gs.map(function (k) { return f.apply(null, [k.idx.map(function (i) { return a[i]; })].concat(d || [])); }), gs.map(function (k) { return chr(k.v); }));
    });
    def('table', 'x', function (x) { var gs = groups(x); return hide(setNames(gs.map(function (g) { return g.idx.length; }), gs.map(function (g) { return chr(g.v); })), '__table', true); });
    def('prop.table', 'x', function (x) { var s = R.sum(x); return R.div(x, s); });
    def('proportions', 'x', function (x) { return R.prop_table(x); });
    def('split', 'x,f', function (x, g) {
        var a = A(x), o = newObj(), df = isDf(x), cols = df ? colsOf(x) : null;
        groups(g).forEach(function (k) { var part = k.idx.map(function (i) { return a[i]; }); o[chr(k.v)] = df ? mkDf(part, cols) : part; });
        return o;
    });
    R.formula = function (lhs, rhs) { return { __class: 'formula', lhs: lhs, rhs: rhs }; };
    def('aggregate', 'x,data,FUN,by,...', function (x, data, f, by) {
        var lhs, rhs;
        if (x && x.__class === 'formula') { lhs = x.lhs; rhs = x.rhs; }
        else fail('aggregate(): use aggregate(value ~ group, data = rows, FUN = sum)');
        f = fun(f);
        if (lhs[0] === '.') lhs = colsOf(data).filter(function (c) { return rhs.indexOf(c) < 0; });
        var ok = data.filter(function (r) { return lhs.concat(rhs).every(function (c) { return !isNA(r[c]); }); });
        var keys = {}, order = [];
        ok.forEach(function (r) { var k = rhs.map(function (c) { return keyOf(r[c]); }).join('\n'); if (!hop.call(keys, k)) { keys[k] = []; order.push(k); } keys[k].push(r); });
        var sortedKeys = orderOf(rhs.slice().reverse().map(function (c) { return order.map(function (k) { return keys[k][0][c]; }); }), [false]);
        return mkDf(sortedKeys.map(function (i) {
            var part = keys[order[i]], o = newObj();
            rhs.forEach(function (c) { o[c] = part[0][c]; });
            lhs.forEach(function (c) { o[c] = one(f(part.map(function (r) { return r[c]; }))); });
            return o;
        }), rhs.concat(lhs));
    });
    def('merge', 'x,y,by,all.x,all', function (x, y, by, allx, all) {
        var cx = colsOf(x), cy = colsOf(y), on = by === undefined ? cx.filter(function (c) { return cy.indexOf(c) >= 0; }) : A(by), out = [];
        var restx = cx.filter(function (c) { return on.indexOf(c) < 0; }), resty = cy.filter(function (c) { return on.indexOf(c) < 0; }), idx = {}, used = {};
        function nx(c) { return resty.indexOf(c) >= 0 ? c + '.x' : c; }
        function ny(c) { return restx.indexOf(c) >= 0 ? c + '.y' : c; }
        function key(r) { return on.map(function (c) { return chr(r[c]); }).join('\n'); }
        y.forEach(function (r, i) { var k = '$' + key(r); (idx[k] = idx[k] || []).push(i); });
        function row(a, b) { var o = newObj(); on.forEach(function (c) { o[c] = (a || b)[c]; }); restx.forEach(function (c) { o[nx(c)] = a ? a[c] : null; }); resty.forEach(function (c) { o[ny(c)] = b ? b[c] : null; }); return o; }
        x.forEach(function (r) { var h = idx['$' + key(r)]; if (h) h.forEach(function (i) { used[i] = true; out.push(row(r, y[i])); }); else if (R_true(allx) || R_true(all)) out.push(row(r, null)); });
        if (R_true(all)) y.forEach(function (r, i) { if (!used[i]) out.push(row(null, r)); });
        var o = orderOf(on.map(function (c) { return out.map(function (r) { return r[c]; }); }), [false]);
        return mkDf(on.length ? o.map(function (i) { return out[i]; }) : out, on.concat(restx.map(nx), resty.map(ny)));
    });
    def('rbind', '...', function (d) {
        var rows = [], cols = null;
        d.forEach(function (x) {
            if (x === undefined || (isArr(x) && !x.length)) { if (x && hop.call(x, '__cols') && x.__cols.length && !cols) cols = x.__cols.slice(); return; }
            var part = isObj(x) ? [x] : isDf(x) ? x : fail('rbind() joins data frames and lists with names');
            if (!cols) cols = isObj(x) ? Object.keys(x) : colsOf(x).slice();
            part.forEach(function (r) {
                var o = newObj();
                if (Object.keys(r).length !== cols.length) fail('numbers of columns of arguments do not match');
                cols.forEach(function (c) { if (!hop.call(r, c)) fail('names do not match previous names: ' + c); o[c] = one(r[c]); });
                rows.push(o);
            });
        });
        return cols ? mkDf(rows, cols) : undefined;
    });
    def('cbind', '...', function (d) { return R.call('data_frame', d, d.__names || d.map(function () { return ''; })); });
    def('modifyList', 'x,val', function (x, v) { var o = copyObj(x); Object.keys(v).forEach(function (k) { o[k] = v[k]; }); return o; });
    // subset(), with() and transform(): names are columns first, then variables
    R.nse = function (d, name, outer) {
        if (isObj(d) && hop.call(d, name)) return d[name];
        if (isArr(d) && colsOf(d).indexOf(name) >= 0) return R.get(d, name);
        return outer();
    };
    R.subset = function (x, cond, cols) {
        if (!isDf(x) && isArr(x) && !x.length) return x;
        var keep = cond ? A(cond(x)) : null;
        var at = [];
        x.forEach(function (r, i) { if (!keep || keep[i % keep.length] === true) at.push(i); });
        var rows = at.map(function (i) { return x[i]; });
        if (!isDf(x)) return rows;
        rows = keepRows(mkDf(rows, colsOf(x).slice()), x, at);
        return cols ? R.sub2(rows, undefined, cols, false) : rows;
    };
    R.with_ = function (x, f) { return f(x); };
    R.transform = function (x, names, fs) { var out = x; names.forEach(function (n, i) { out = setColumn(out, n, fs[i](x)); }); return out; };

    // ------------------------------------------------------------------ text
    function textMap(name, f) { def(name, 'x', function (x) { return x === undefined ? [] : map1(x, function (v) { return v === null ? null : f(chr(v)); }); }); }
    textMap('toupper', function (s) { return s.toUpperCase(); });
    textMap('tolower', function (s) { return s.toLowerCase(); });
    def('nchar', 'x,type', function (x) { return x === undefined ? [] : map1(x, function (v) { return v === null ? 2 : chr(v).length; }); });
    def('trimws', 'x,which', function (x, w) { return map1(x, function (v) { if (v === null) return null; v = chr(v); if (w !== 'right') v = v.replace(/^[ \t\r\n]+/, ''); if (w !== 'left') v = v.replace(/[ \t\r\n]+$/, ''); return v; }); });
    function joinAll(d, sep, collapse) {
        var ls = d.filter(function (v) { return v !== undefined && !(isArr(v) && v.length === 0); }).map(function (v) { return A(v); }), n = 0, out = [];
        ls.forEach(function (a) { n = Math.max(n, a.length); });
        for (var i = 0; i < n; i++) out.push(ls.map(function (a) { return chr(a[i % a.length]); }).join(sep));
        if (collapse !== undefined && collapse !== null) return out.join(chr(collapse));
        return one(out);
    }
    def('paste', '...,sep,collapse', function (d, sep, col) { return joinAll(d, sep === undefined ? ' ' : chr(sep), col); });
    def('paste0', '...,collapse', function (d, col) { return joinAll(d, '', col); });
    def('toString', 'x,collapse', function (x, col) { return joinAll([x], '', col === undefined ? ', ' : col); });
    def('substr', 'x,start,stop', function (x, a, b) { return map1(x, function (v) { return v === null ? null : chr(v).substring(Math.max(0, a - 1), Math.max(0, b)); }); });
    def('substring', 'text,first,last', function (x, a, b) {
        return zip(zip(x, a, function (s, p) { return s === null ? null : chr(s).substring(Math.max(0, p - 1)); }), b === undefined ? 1000000 : zip(b, a, function (q, p) { return q - Math.max(1, p) + 1; }), function (s, n) { return s === null ? null : s.substring(0, Math.max(0, n)); });
    });
    var classes = { alpha: 'A-Za-z\\u00C0-\\u024F', digit: '0-9', alnum: 'A-Za-z0-9\\u00C0-\\u024F', space: '\\s', upper: 'A-Z', lower: 'a-z', blank: ' \\t', punct: '!-\\/:-@\\[-`{-~' };
    function regex(p, flags, fixed, icase) {
        p = chr(p);
        if (R_true(fixed)) p = p.replace(/[\\^$.*+?()[\]{}|]/g, '\\$&');
        else p = p.replace(/\[:(\w+):\]/g, function (a, c) { return classes[c] || a; }).replace(/^\(\?i\)/, function () { icase = true; return ''; });
        try { return new RegExp(p, flags + (R_true(icase) ? 'i' : '')); } catch (e) { fail('invalid regular expression "' + p + '"'); }
    }
    function replacer(flags) {
        return function (p, r, x, icase, fixed) {
            var re = regex(p, flags, fixed, icase), to = chr(r);
            to = R_true(fixed) ? to.replace(/\$/g, '$$$$') : to.replace(/\$/g, '$$$$').replace(/\\(\d)/g, '$$$1').replace(/\\\\/g, '\\');
            return map1(x, function (v) { return v === null ? null : chr(v).replace(re, to); });
        };
    }
    def('gsub', 'pattern,replacement,x,ignore.case,fixed,perl', replacer('g'));
    def('sub', 'pattern,replacement,x,ignore.case,fixed,perl', replacer(''));
    def('grepl', 'pattern,x,ignore.case,fixed,perl', function (p, x, i, f) { var re = regex(p, '', f, i); return map1(x, function (v) { return v !== null && re.test(chr(v)); }); });
    def('grep', 'pattern,x,ignore.case,value,fixed,perl', function (p, x, i, value, f) { var re = regex(p, '', f, i), out = []; A(x).forEach(function (v, k) { if (v !== null && re.test(chr(v))) out.push(R_true(value) ? v : k + 1); }); return out; });
    def('regmatches', 'x,m', function (x, m) { return m(x); });
    def('gregexpr', 'pattern,text,ignore.case,fixed,perl', function (p, t, i, f) { return function (x) { return asList(A(x).map(function (v) { return chr(v).match(regex(p, 'g', f, i)) || []; })); }; });
    def('regexpr', 'pattern,text,ignore.case,fixed,perl', function (p, t, i, f) { return function (x) { var out = []; A(x).forEach(function (v) { var m = regex(p, '', f, i).exec(chr(v)); if (m) out.push(m[0]); }); return out; }; });
    def('strsplit', 'x,split,fixed,perl', function (x, s, fixed) {
        return asList(A(x).map(function (v) {
            if (v === null) return [null];
            v = chr(v);
            if (s === '' || s === undefined) return v.split('');
            var parts = v.split(regex(s, '', fixed));
            if (parts.length && parts[parts.length - 1] === '') parts.pop();
            return parts;
        }));
    });
    def('startsWith', 'x,prefix', function (x, p) { return zip(x, p, function (v, q) { return v === null ? null : chr(v).substring(0, q.length) === q; }); });
    def('endsWith', 'x,suffix', function (x, p) { return zip(x, p, function (v, q) { v = chr(v); return v.length >= q.length && v.substring(v.length - q.length) === q; }); });
    def('strrep', 'x,times', function (x, n) { return zip(x, n, function (v, k) { var s = ''; for (var i = 0; i < k; i++) s += chr(v); return s; }); });
    def('utf8ToInt', 'x', function (x) { return one(chr(one(x)).split('').map(function (c) { return c.charCodeAt(0); })); });
    def('intToUtf8', 'x', function (x) { return A(x).map(function (c) { return String.fromCharCode(c); }).join(''); });
    def('strtoi', 'x,base', function (x, b) { return map1(x, function (v) { var n = parseInt(v, b || 10); return isNaN(n) ? null : n; }); });
    def('chartr', 'old,new,x', function (o, n, x) { return map1(x, function (v) { return chr(v).split('').map(function (c) { var i = o.indexOf(c); return i < 0 ? c : n.charAt(i); }).join(''); }); });
    def('sprintf', 'fmt,...', function (fmt, d) {
        var ls = [fmt].concat(d).map(A), n = 0, out = [];
        if (ls.some(function (a) { return !a.length; })) return [];
        ls.forEach(function (a) { n = Math.max(n, a.length); });
        for (var i = 0; i < n; i++) {
            var k = 1;
            out.push(chr(ls[0][i % ls[0].length]).replace(/%(?:(\d+)\$)?([-+0 #]*)(\*|\d+)?(?:\.(\d+))?([a-zA-Z%])/g, function (all, pos, flags, w, prec, conv) {
                if (conv === '%') return '%';
                if (w === '*') { w = String(ls[k][i % ls[k].length]); k++; }
                if (!pos && k >= ls.length) fail('too few arguments');
                var a = pos ? ls[Number(pos)] : ls[k++], v = one(a[i % a.length]), spec = '%' + flags + (w || '') + (prec !== undefined ? '.' + prec : '');
                if (conv === 's') return __printf(spec + 's', chr(v));
                if (conv === 'd' || conv === 'i') {
                    if (typeof v === 'boolean') v = Number(v);
                    if (typeof v === 'number' && v % 1 !== 0 && isFinite(v)) fail("invalid format '" + all + "'; use format %f, %e, %g or %a for numeric objects");
                    if (typeof v === 'string') fail("invalid format '" + all + "'; use format %s for character objects");
                }
                if (typeof v === 'string') fail("invalid format '" + all + "'; use format %s for character objects");
                if (isNA(v) || !isFinite(v)) return __printf('%' + flags.replace(/0/g, '') + (w || '') + 's', chr(v));
                if (conv === 'g' || conv === 'G') return __printf('%' + flags + (w || '') + 's', numText(v, prec === undefined ? 6 : Math.max(1, Number(prec))));
                if ((conv === 'e' || conv === 'E')) { var e = v.toExponential(prec === undefined ? 6 : Number(prec)).replace(/e([+-])(\d)$/, 'e$10$2'); return __printf('%' + flags + (w || '') + 's', conv === 'E' ? e.toUpperCase() : e); }
                if (/0/.test(flags) && !/-/.test(flags) && w && v < 0 && 'dif'.indexOf(conv) >= 0) { var t = __printf('%0' + (Number(w) - 1) + (prec !== undefined ? '.' + prec : '') + conv, -v); return '-' + t; }
                return __printf(spec + conv, conv === 'f' && prec !== undefined && Number(prec) <= 15 ? Number(fixed(v, Number(prec))) : v);
            }));
        }
        return one(out);
    });
    function group(s, mark) { if (!mark) return s; var p = /^(-?)(\d+)(.*)$/.exec(s); return p ? p[1] + __group(p[2]).split(',').join(mark) + p[3] : s; }
    var DAYS = ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'];
    var MONTHS = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'];
    function yday(d) { return Math.round((Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) - Date.UTC(d.getFullYear(), 0, 1)) / DAY); }
    function isoWeek(d) { var t = new Date(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate())), day = t.getUTCDay() || 7; t.setUTCDate(t.getUTCDate() + 4 - day); return Math.ceil(((t - Date.UTC(t.getUTCFullYear(), 0, 1)) / DAY + 1) / 7); }
    function strftime(d, f) {
        return f.replace(/%([a-zA-Z%])/g, function (all, c) {
            switch (c) {
            case 'Y': return String(d.getFullYear());
            case 'y': return __pad2(d.getFullYear() % 100);
            case 'm': return __pad2(d.getMonth() + 1);
            case 'd': return __pad2(d.getDate());
            case 'e': return padL(String(d.getDate()), 2);
            case 'H': return __pad2(d.getHours());
            case 'I': return __pad2(d.getHours() % 12 || 12);
            case 'M': return __pad2(d.getMinutes());
            case 'S': return __pad2(d.getSeconds());
            case 'p': return d.getHours() < 12 ? 'AM' : 'PM';
            case 'B': return MONTHS[d.getMonth()];
            case 'b': case 'h': return MONTHS[d.getMonth()].substring(0, 3);
            case 'A': return DAYS[d.getDay()];
            case 'a': return DAYS[d.getDay()].substring(0, 3);
            case 'j': return padL(String(yday(d) + 1), 3).replace(/ /g, '0');
            case 'u': return String(d.getDay() || 7);
            case 'w': return String(d.getDay());
            case 'V': return __pad2(isoWeek(d));
            case 'U': return __pad2(Math.floor((yday(d) + 7 - d.getDay()) / 7));
            case 'W': return __pad2(Math.floor((yday(d) + 7 - (d.getDay() + 6) % 7) / 7));
            case 'F': return strftime(d, '%Y-%m-%d');
            case 'T': return strftime(d, '%H:%M:%S');
            case 'D': return strftime(d, '%m/%d/%y');
            case '%': return '%';
            }
            return all;
        });
    }
    def('format', 'x,format,digits,nsmall,big.mark,width,justify,trim', function (x, f, digits, nsmall, mark, width, justify, trim) {
        var a = A(x), out;
        if (hasDate(x)) return map1(x, function (d) { return d === null ? null : f === undefined ? dateText(d) : strftime(d, chr(f)); });
        if (allNum(a) && a.length) {
            var d = digits === undefined ? 7 : digits, dec = 0;
            out = numColumn(a, d);
            out = out.map(function (s, i) {
                if (typeof a[i] !== 'number' || !isFinite(a[i])) return s;
                var p = s.indexOf('.'), have = p < 0 ? 0 : s.length - p - 1;
                if (nsmall !== undefined && have < nsmall) s = fixed(a[i], nsmall);
                return group(s, mark);
            });
        } else out = a.map(function (v) { return chr(v, 7); });
        var w = Math.max(width || 0, R_true(trim) ? 0 : maxLen(out)), left = !allNum(a);
        out = out.map(function (s) { return left && justify !== 'right' ? padR(s, w) : padL(s, w); });
        return one(isArr(x) && x.__names ? setNames(out, x.__names) : out);
    });
    def('formatC', 'x,width,digits,format,flag,mode,big.mark', function (x, w, digits, f, flag, mode, mark) {
        flag = flag === undefined ? '' : flag;
        return map1(x, function (v) {
            var s;
            if (typeof v === 'string') s = v;
            else if (isNA(v)) s = 'NA';
            else if (f === 'd') s = String(round(v, 0));
            else if (f === 'f') s = fixed(v, digits === undefined ? 4 : digits);
            else if (f === 'e') s = __printf('%.' + (digits === undefined ? 4 : digits) + 'e', v).replace(/e([+-])(\d)$/, 'e$10$2');
            else s = numText(v, digits === undefined ? (v % 1 === 0 ? 15 : 4) : Math.max(1, digits));
            if (typeof v !== 'string') s = group(s, mark);
            if (/\+/.test(flag) && v >= 0) s = '+' + s;
            w = w || 0;
            if (w < 0) return padR(s, -w);
            if (/-/.test(flag)) return padR(s, w);
            if (/0/.test(flag)) { var neg = s.charAt(0) === '-'; if (neg) s = s.substring(1); while (s.length < w - (neg ? 1 : 0)) s = '0' + s; return neg ? '-' + s : s; }
            return padL(s, w);
        });
    });
    def('prettyNum', 'x,big.mark', function (x, mark) { return map1(x, function (v) { return group(chr(v, 7), mark); }); });
    def('format.Date', 'x,format', function (x, f) { return R.call('format', [x, f], ['', 'format']); });
    def('strftime', 'x,format', function (x, f) { return map1(x, function (d) { return d === null ? null : strftime(isDate(d) ? d : toDate(d), f === undefined ? '%Y-%m-%d %H:%M:%S' : f); }); });
    def('shQuote', 'string', function (x) { return map1(x, function (v) { return "'" + chr(v) + "'"; }); });
    def('dQuote', 'x,q', function (x) { return map1(x, function (v) { return '"' + chr(v) + '"'; }); });
    def('sQuote', 'x,q', function (x) { return map1(x, function (v) { return "'" + chr(v) + "'"; }); });
    def('basename', 'path', function (x) { return map1(x, function (v) { return v.replace(/[\/\\]+$/, '').replace(/^.*[\/\\]/, ''); }); });
    def('dirname', 'path', function (x) { return map1(x, function (v) { return /[\/\\]/.test(v) ? v.replace(/[\/\\][^\/\\]*$/, '') || '/' : '.'; }); });
    def('file.path', '...', function (d) { return joinAll(d, '/'); });

    // ------------------------------------------------------------------ dates
    function dayOnly(d) { return d === null ? null : d.__date ? d : hide(new Date(d.getFullYear(), d.getMonth(), d.getDate()), '__date', true); }
    function toDate(s, f) {
        if (s === null || s === undefined) return null;
        if (isDate(s)) return s;
        if (typeof s === 'number') return dayDate(s);
        s = String(s);
        var fmts = f === undefined ? ['%Y-%m-%d %H:%M:%S', '%Y-%m-%dT%H:%M:%S', '%Y-%m-%d %H:%M', '%Y-%m-%d', '%Y/%m/%d'] : A(f);
        for (var i = 0; i < fmts.length; i++) {
            var order = [], src = fmts[i].replace(/[.*+?^${}()|[\]\\]/g, '\\$&').replace(/%([a-zA-Z])/g, function (all, c) {
                order.push(c);
                return c === 'Y' ? '(\\d{4})' : c === 'B' || c === 'b' ? '([A-Za-z]+)' : c === 'p' ? '([AaPp][Mm])' : '(\\d{1,2})';
            }), m = new RegExp('^\\s*' + src).exec(s);
            if (!m) continue;
            var p = { Y: 1970, m: 1, d: 1, H: 0, M: 0, S: 0 }, pm = null;
            for (var k = 0; k < order.length; k++) {
                var c = order[k], v = m[k + 1];
                if (c === 'B' || c === 'b') { p.m = 0; for (var q = 0; q < 12; q++) if (MONTHS[q].substring(0, 3).toLowerCase() === v.substring(0, 3).toLowerCase()) p.m = q + 1; }
                else if (c === 'y') p.Y = Number(v) + (Number(v) < 69 ? 2000 : 1900);
                else if (c === 'I') p.H = Number(v);
                else if (c === 'p') pm = v.toLowerCase();
                else p[c] = Number(v);
            }
            if (pm) p.H = p.H % 12 + (pm === 'pm' ? 12 : 0);
            var d = new Date(p.Y, p.m - 1, p.d, p.H, p.M, p.S);
            if (d.getMonth() !== p.m - 1 || d.getDate() !== p.d) return null;
            return d;
        }
        return null;
    }
    def('Sys.time', '', function () { return new Date(); });
    def('Sys.Date', '', function () { return dayOnly(new Date()); });
    def('date', '', function () { return strftime(new Date(), '%a %b %d %H:%M:%S %Y'); });
    def('as.Date', 'x,format,tryFormats,origin', function (x, f) { return map1(x, function (v) { return dayOnly(toDate(v, f)); }); });
    def('as.POSIXct', 'x,tz,format', function (x, tz, f) { return map1(x, function (v) { return toDate(v, f); }); });
    def('strptime', 'x,format', function (x, f) { return R.call('as_POSIXct', [x, f], ['', 'format']); });
    def('weekdays', 'x,abbreviate', function (x, ab) { return map1(x, function (d) { var n = DAYS[d.getDay()]; return R_true(ab) ? n.substring(0, 3) : n; }); });
    def('months', 'x,abbreviate', function (x, ab) { return map1(x, function (d) { var n = MONTHS[d.getMonth()]; return R_true(ab) ? n.substring(0, 3) : n; }); });
    def('difftime', 'time1,time2,units', function (a, b, units) {
        var f = { secs: 1000, mins: 60000, hours: 3600000, days: DAY, weeks: 7 * DAY }[units === undefined ? 'days' : units];
        return zip(a, b, function (x, y) { x = toDate(x); y = toDate(y); return isNA(x) || isNA(y) ? null : x.__date && y.__date ? (dayNumber(x) - dayNumber(y)) * DAY / f : (x.getTime() - y.getTime()) / f; });
    });

    // ------------------------------------------------------------------ output and errors
    def('print', 'x,digits', function (x) { lines(x).forEach(function (l) { app.print(l); }); return x; });
    def('cat', '...,sep,fill', function (d, sep, fill_) {
        var s = '', sp = sep === undefined ? ' ' : chr(sep), parts = [];
        d.forEach(function (v) { A(isAtom(v) ? v : R.unlist(v)).forEach(function (e) { parts.push(chr(e, 7)); }); });
        parts.forEach(function (p, i) { s += p; if (i + 1 < parts.length) s += sp; });
        __cout(s + (R_true(fill_) ? '\n' : ''));
    });
    def('message', '...', function (d) { __flush(); app.print(joinAll(d, '') || ''); });
    def('writeLines', 'text,sep', function (x) { __flush(); A(x).forEach(function (l) { app.print(chr(l)); }); });
    // tryCatch(..., warning = function(w) ...) wants warnings as errors
    var catching = 0;
    function Warning(text) { var e = new Error(text); e.__warning = true; return e; }
    function signal(text) { if (catching > 0) throw Warning(text); }
    R.warn = function (n) { catching = Math.max(0, catching + n); };
    R.isWarning = function (e) { return !!(e && e.__warning); };
    def('warning', '...,call.', function (d) { signal(joinAll(d, '')); __flush(); app.print('Warning: ' + joinAll(d, '')); });
    def('stop', '...,call.', function (d) { if (d.length === 1 && d[0] instanceof Error) throw d[0]; throw new Error(d.length ? joinAll(d, '') : ''); });
    def('stopifnot', '...', function (d) { d.forEach(function (x, i) { if (!A(x).every(function (v) { return v === true; })) throw new Error(d.__names && d.__names[i] ? d.__names[i] : 'condition ' + (i + 1) + ' of stopifnot() is not TRUE'); }); });
    def('conditionMessage', 'c', function (e) { return R.msg(e); });
    R.msg = function (e) { return e && e.message !== undefined ? String(e.message) : chr(e); };
    R.tryError = function (e, silent) { if (!R_true(silent)) app.print('Error : ' + R.msg(e)); return { __class: 'try-error', message: R.msg(e) }; };
    def('identity', 'x', function (x) { return x; });
    def('invisible', 'x', function (x) { return x; });
    def('suppressWarnings', 'expr', function (x) { return x; });
    def('suppressMessages', 'expr', function (x) { return x; });
    R.pi = Math.PI;
    R.letters = 'abcdefghijklmnopqrstuvwxyz'.split('');
    R.LETTERS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ'.split('');
    R.month_name = MONTHS;
    R.month_abb = MONTHS.map(function (m) { return m.substring(0, 3); });

    // the same functions under names that no other language reserves (and, or, not, Mod, Sub, class)
    var OTHER = { both: 'and', either: 'or', invert: 'not', modulo: 'mod', replace_first: 'sub', class_of: 'class' };
    Object.keys(OTHER).forEach(function (n) { R[n] = R[OTHER[n]]; });

    // Python reaches these functions as js.RLang.<name>. Names of a vector, the columns of a table and
    // dates would be lost on the way there and back: they travel with the values.
    R.toPython = function (v) {
        if (isDate(v)) return { __r: 'date', time: v.getTime(), text: dateText(v), day: !!v.__date };
        if (isArr(v)) {
            if (isDf(v)) { var cols = colsOf(v); return { __r: 'table', cols: cols.slice(), rows: v.map(function (r) { return cols.map(function (c) { return R.toPython(r[c]); }); }) }; }
            var items = v.map(R.toPython);
            if (!v.__names && !v.__levels && !v.__list && !v.__table) return items;
            return { __r: 'vector', items: items, names: v.__names || null, levels: v.__levels || null, list: !!v.__list, table: !!v.__table };
        }
        if (isObj(v)) { var o = {}; Object.keys(v).forEach(function (k) { o[k] = R.toPython(v[k]); }); return { __r: 'object', keys: Object.keys(v), values: Object.keys(v).map(function (k) { return o[k]; }) }; }
        return v;
    };
    R.fromPython = function (v) {
        if (v === null || typeof v !== 'object' || isDate(v)) return v;
        if (isArr(v)) return v.map(R.fromPython);
        if (v.__js) return v.__js.split('.').reduce(function (o, k) { return o[k]; }, global);
        if (v.__r === 'date') { var d = new Date(v.time); return v.day ? hide(d, '__date', true) : d; }
        if (v.__r === 'table') return mkDf(v.rows.map(function (r) { var o = newObj(); v.cols.forEach(function (c, i) { o[c] = R.fromPython(r[i]); }); return o; }), v.cols.slice());
        if (v.__r === 'vector') {
            var a = v.items.map(R.fromPython);
            if (v.names) hide(a, '__names', v.names.slice());
            if (v.levels) hide(a, '__levels', v.levels.slice());
            if (v.list) asList(a);
            if (v.table) hide(a, '__table', true);
            return a;
        }
        var m = newObj();
        if (v.__r === 'object') v.keys.forEach(function (k, i) { m[k] = R.fromPython(v.values[i]); });
        else Object.keys(v).forEach(function (k) { m[k] = R.fromPython(v[k]); });
        return m;
    };

    // JavaScript's view of values, used by code that was converted to R: "a || b", conditions that
    // are not TRUE or FALSE, and elements, sizes and members of values that can be a text or a list.
    this.orElse = function (a, b) { return a ? a : b; };
    this.plus = function (a, b) { return a + b; };
    this.truthy = function (a) { return !!a; };
    this.itemAt = function (x, k) { return x === null || x === undefined ? undefined : x[k]; };            // a position from 0, or a name
    this.withItem = function (x, k, v) { if (x === null || x === undefined) x = typeof k === 'number' ? [] : new __Map(); x[k] = v; return x; };
    this.sizeOf = function (x) { return x === null || x === undefined ? 0 : typeof x === 'string' ? x.length : R.length(x); };
    this.holds = function (x, v) { return x !== null && x !== undefined && (typeof x === 'string' ? x.indexOf(v) >= 0 : isObj(x) ? hop.call(x, v) : A(x).indexOf(v) >= 0); };
}).call(this, RLang);
