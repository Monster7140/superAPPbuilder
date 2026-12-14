// Code converter: translates a script module between the six languages of the builder
// (JavaScript, Python, VBA, C#, Java, C++).
//
// Front ends: JavaScript is parsed with acorn. VBA, C#, Java and C++ are first translated to
// JavaScript by the builder's own translators (the same ones that run the code), then parsed.
// Python has its own parser here (the scripting subset: def, if/elif/else, for, while,
// try/except, assignments, calls, f-strings, lists and dicts).
// The tree is then "raised": translator helpers (__cat, __iter loops, __cout...) and
// language-specific idioms (print, MsgBox, len, Console.WriteLine...) become neutral nodes.
// Back ends write idiomatic code for each target language, keeping comments and handler names.
// Anything that has no equivalent in the target is kept as a "TODO" comment with the
// original text, and reported as a warning, so nothing is lost silently.
//
// ES5 only (runs in QJSEngine of Qt 5.7+).
var __Convert = (function () {
    'use strict';

    function ConvertError(msg) { this.message = msg; }

    // -----------------------------------------------------------------------------------------
    // JavaScript front end
    // -----------------------------------------------------------------------------------------
    function parseJs(code) {
        var comments = [];
        var ast = acorn.parse(code, {
            ecmaVersion: 5, locations: true, preserveParens: true, allowReturnOutsideFunction: true, allowHashBang: true,
            onComment: function (block, text, s, e, sl, el) {
                comments.push({ text: text, line: sl.line, endLine: el.line, block: block, start: s });
            }
        });
        return { body: ast.body, comments: comments };
    }

    // -----------------------------------------------------------------------------------------
    // Python front end (tokenizer + recursive descent parser to ESTree-like nodes)
    // -----------------------------------------------------------------------------------------
    var PY_OPS = ['**=', '//=', '>>=', '<<=', '->', '**', '//', '==', '!=', '<=', '>=', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=',
        '<<', '>>', '+', '-', '*', '/', '%', '<', '>', '=', '(', ')', '[', ']', '{', '}', ',', ':', '.', ';', '@', '&', '|', '^', '~'];

    function pyTokenize(src) {
        var toks = [], comments = [];
        var lines = src.replace(/\r\n?/g, '\n').split('\n');
        var indents = [0], depth = 0, cont = false;
        for (var ln = 0; ln < lines.length; ln++) {
            var line = lines[ln], i = 0, lineNo = ln + 1;
            if (depth === 0 && !cont) {
                var col = 0;
                while (i < line.length && (line[i] === ' ' || line[i] === '\t')) { col += line[i] === '\t' ? 8 - (col % 8) : 1; i++; }
                if (i >= line.length) continue;
                if (line[i] === '#') { comments.push({ text: line.substring(i + 1), line: lineNo, endLine: lineNo }); continue; }
                if (col > indents[indents.length - 1]) { indents.push(col); toks.push({ t: 'INDENT', line: lineNo }); }
                while (col < indents[indents.length - 1]) { indents.pop(); toks.push({ t: 'DEDENT', line: lineNo }); }
                if (col !== indents[indents.length - 1]) throw new ConvertError('Python: inconsistent indentation on line ' + lineNo);
            }
            cont = false;
            while (i < line.length) {
                var c = line[i];
                if (c === ' ' || c === '\t') { i++; continue; }
                if (c === '#') { comments.push({ text: line.substring(i + 1), line: lineNo, endLine: lineNo, trailing: true }); break; }
                if (c === '\\' && i === line.length - 1) { cont = true; i++; break; }
                var m = /^([rRbBuUfF]{0,2})('''|"""|'|")/.exec(line.substring(i));
                if (m && (m[1] === '' || /^[rRbBuUfF]+$/.test(m[1]))) {
                    var prefix = m[1].toLowerCase(), q = m[2], j = i + m[0].length, val = '';
                    var startLine = lineNo;
                    for (;;) {
                        if (j >= line.length) {
                            if (q.length === 3 && ln + 1 < lines.length) { val += '\n'; ln++; line = lines[ln]; lineNo = ln + 1; j = 0; continue; }
                            throw new ConvertError('Python: unterminated string on line ' + startLine);
                        }
                        if (line.substr(j, q.length) === q) { j += q.length; break; }
                        if (line[j] === '\\' && prefix.indexOf('r') < 0) {
                            var n = line[j + 1];
                            var map = { n: '\n', t: '\t', r: '\r', '\\': '\\', "'": "'", '"': '"', '0': '\0' };
                            if (n === undefined) { j++; continue; }
                            val += map.hasOwnProperty(n) ? map[n] : '\\' + n;
                            j += 2;
                            continue;
                        }
                        val += line[j++];
                    }
                    toks.push({ t: 'STR', v: val, f: prefix.indexOf('f') >= 0, line: startLine });
                    i = j;
                    continue;
                }
                m = /^(0[xX][0-9a-fA-F_]+|(\d[\d_]*\.?[\d_]*|\.\d[\d_]*)([eE][+-]?\d+)?)/.exec(line.substring(i));
                if (m && m[0] !== '.') { toks.push({ t: 'NUM', v: Number(m[0].replace(/_/g, '')), line: lineNo }); i += m[0].length; continue; }
                m = /^[A-Za-z_À-￿][A-Za-z0-9_À-￿]*/.exec(line.substring(i));
                if (m) { toks.push({ t: 'NAME', v: m[0], line: lineNo }); i += m[0].length; continue; }
                var op = null;
                for (var k = 0; k < PY_OPS.length; k++) if (line.substr(i, PY_OPS[k].length) === PY_OPS[k]) { op = PY_OPS[k]; break; }
                if (!op) throw new ConvertError('Python: unexpected character "' + c + '" on line ' + lineNo);
                if (op === '(' || op === '[' || op === '{') depth++;
                if (op === ')' || op === ']' || op === '}') depth = Math.max(0, depth - 1);
                toks.push({ t: 'OP', v: op, line: lineNo });
                i += op.length;
            }
            if (depth === 0 && !cont && toks.length && toks[toks.length - 1].t !== 'NEWLINE' && toks[toks.length - 1].t !== 'INDENT' &&
                toks[toks.length - 1].t !== 'DEDENT') toks.push({ t: 'NEWLINE', line: lineNo });
        }
        if (toks.length && toks[toks.length - 1].t !== 'NEWLINE') toks.push({ t: 'NEWLINE', line: lines.length });
        while (indents.length > 1) { indents.pop(); toks.push({ t: 'DEDENT', line: lines.length }); }
        toks.push({ t: 'EOF', line: lines.length + 1 });
        return { toks: toks, comments: comments, lines: lines };
    }

    function L(line) { return { start: { line: line }, end: { line: line } }; }
    function id(name, line) { return { type: 'Identifier', name: name, loc: L(line || 0) }; }
    function lit(v, line) { return { type: 'Literal', value: v, loc: L(line || 0) }; }
    function call(callee, args, line) { return { type: 'CallExpression', callee: callee, arguments: args, loc: L(line || 0) }; }
    function member(obj, prop, line) { return { type: 'MemberExpression', object: obj, property: id(prop, line), computed: false, loc: L(line || 0) }; }

    function PyParser(src, knownNames) {
        var tk = pyTokenize(src);
        this.toks = tk.toks;
        this.comments = tk.comments;
        this.lines = tk.lines;
        this.p = 0;
        this.known = knownNames || [];
    }
    PyParser.prototype = {
        peek: function (o) { return this.toks[this.p + (o || 0)]; },
        next: function () { return this.toks[this.p++]; },
        isOp: function (v, o) { var t = this.peek(o); return t.t === 'OP' && t.v === v; },
        isName: function (v, o) { var t = this.peek(o); return t.t === 'NAME' && t.v === v; },
        eatOp: function (v) { if (this.isOp(v)) { this.p++; return true; } return false; },
        eatName: function (v) { if (this.isName(v)) { this.p++; return true; } return false; },
        expectOp: function (v) { if (!this.eatOp(v)) this.fail('"' + v + '" expected'); },
        fail: function (msg) { throw new ConvertError('Python line ' + this.peek().line + ': ' + msg); },
        unsupported: function (what) { var e = new ConvertError(what); e.unsupported = true; throw e; },

        program: function () {
            var body = [];
            while (this.peek().t !== 'EOF') {
                if (this.peek().t === 'NEWLINE') { this.p++; continue; }
                this.statementInto(body);
            }
            return { body: body, comments: this.comments };
        },
        // Parses one statement; on anything unsupported the whole statement (with its block) is
        // kept as an Unsupported node holding the original lines.
        statementInto: function (body) {
            var start = this.p, line = this.peek().line;
            try {
                var s = this.statement();
                if (s) { if (s.type === 'Many') Array.prototype.push.apply(body, s.list); else body.push(s); }
            } catch (e) {
                if (!(e instanceof ConvertError)) throw e;
                this.p = start;
                var endLine = this.skipStatement();
                body.push({ type: 'Unsupported', text: this.lines.slice(line - 1, endLine).join('\n'), reason: e.message, loc: { start: { line: line }, end: { line: endLine } } });
            }
        },
        skipStatement: function () {
            var depth = 0, last = this.peek().line;
            while (this.peek().t !== 'EOF') {
                var t = this.next();
                last = t.line;
                if (t.t === 'NEWLINE') {
                    if (this.peek().t === 'INDENT') {
                        this.p++;
                        depth = 1;
                        while (depth > 0 && this.peek().t !== 'EOF') {
                            var u = this.next();
                            if (u.t === 'INDENT') depth++;
                            else if (u.t === 'DEDENT') depth--;
                            else last = u.line;
                        }
                        // else/elif/except/finally clauses belong to the same statement
                        if (this.isName('else') || this.isName('elif') || this.isName('except') || this.isName('finally')) continue;
                    }
                    break;
                }
            }
            return last;
        },
        block: function () {
            this.expectOp(':');
            var body = [];
            if (this.peek().t !== 'NEWLINE') {   // one-line suite: if x: y
                this.simpleStatementsInto(body);
                return body;
            }
            this.p++;
            if (this.peek().t !== 'INDENT') this.fail('indented block expected');
            this.p++;
            while (this.peek().t !== 'DEDENT' && this.peek().t !== 'EOF') {
                if (this.peek().t === 'NEWLINE') { this.p++; continue; }
                this.statementInto(body);
            }
            this.p++;
            return body;
        },
        simpleStatementsInto: function (body) {
            for (;;) {
                var s = this.simpleStatement();
                if (s) body.push(s);
                if (!this.eatOp(';')) break;
                if (this.peek().t === 'NEWLINE') break;
            }
            if (this.peek().t === 'NEWLINE') this.p++;
            else this.fail('end of line expected');
        },
        statement: function () {
            var t = this.peek(), line = t.line;
            if (t.t === 'OP' && t.v === '@') this.unsupported('decorators');
            if (t.t === 'NAME') {
                switch (t.v) {
                case 'def': {
                    this.p++;
                    var name = this.next();
                    if (name.t !== 'NAME') this.fail('function name expected');
                    this.expectOp('(');
                    var params = [];
                    while (!this.isOp(')')) {
                        if (this.isOp('*') || this.isOp('**')) this.unsupported('*args / **kwargs parameters');
                        var pn = this.next();
                        if (pn.t !== 'NAME') this.fail('parameter name expected');
                        var param = id(pn.v, line);
                        if (this.eatOp(':')) this.expression();   // type hint
                        if (this.eatOp('=')) param = { type: 'AssignmentPattern', left: param, right: this.expression() };
                        params.push(param);
                        if (!this.eatOp(',')) break;
                    }
                    this.expectOp(')');
                    if (this.eatOp('->')) this.expression();
                    var body = this.block();
                    var q = this.p - 1;
                    while (q > 0 && (this.toks[q].t === 'DEDENT' || this.toks[q].t === 'NEWLINE' || this.toks[q].t === 'INDENT')) q--;
                    var endLine = this.toks[q].line;
                    return { type: 'FunctionDeclaration', id: id(name.v, line), params: params, body: { type: 'BlockStatement', body: body },
                             loc: { start: { line: line }, end: { line: endLine } } };
                }
                case 'if': {
                    this.p++;
                    var test = this.expression();
                    var cons = this.block();
                    var node = { type: 'IfStatement', test: test, consequent: { type: 'BlockStatement', body: cons }, alternate: null, loc: L(line) };
                    var cur = node;
                    for (;;) {
                        if (this.isName('elif')) {
                            var el = this.next().line;
                            var t2 = this.expression();
                            var c2 = this.block();
                            cur.alternate = { type: 'IfStatement', test: t2, consequent: { type: 'BlockStatement', body: c2 }, alternate: null, loc: L(el) };
                            cur = cur.alternate;
                        } else if (this.isName('else')) {
                            this.p++;
                            cur.alternate = { type: 'BlockStatement', body: this.block() };
                            break;
                        } else break;
                    }
                    return node;
                }
                case 'for': {
                    this.p++;
                    var target = this.targetList();
                    if (!this.eatName('in')) this.fail('"in" expected');
                    var iter = this.expressionList();
                    var fbody = { type: 'BlockStatement', body: this.block() };
                    if (this.isName('else')) this.unsupported('for ... else');
                    if (target.type !== 'Identifier') this.unsupported('for with several loop variables');
                    if (iter.type === 'CallExpression' && iter.callee.type === 'Identifier' && iter.callee.name === 'range') {
                        var a = iter.arguments;
                        if (a.length < 1 || a.length > 3) this.unsupported('range() with these arguments');
                        return { type: 'ForRange', id: target, from: a.length === 1 ? lit(0) : a[0], to: a.length === 1 ? a[0] : a[1],
                                 step: a.length === 3 ? a[2] : null, inclusive: false, body: fbody, loc: L(line) };
                    }
                    return { type: 'ForEach', id: target, iter: iter, body: fbody, loc: L(line) };
                }
                case 'while': {
                    this.p++;
                    var wt = this.expression();
                    var wb = this.block();
                    if (this.isName('else')) this.unsupported('while ... else');
                    return { type: 'WhileStatement', test: wt, body: { type: 'BlockStatement', body: wb }, loc: L(line) };
                }
                case 'try': {
                    this.p++;
                    var tb = this.block();
                    var handler = null, finalizer = null;
                    while (this.isName('except')) {
                        if (handler) this.unsupported('several except clauses');
                        this.p++;
                        var param = id('e', line);
                        if (!this.isOp(':')) {
                            this.expression();
                            if (this.eatName('as')) param = id(this.next().v, line);
                        }
                        handler = { type: 'CatchClause', param: param, body: { type: 'BlockStatement', body: this.block() } };
                    }
                    if (this.isName('else')) this.unsupported('try ... else');
                    if (this.eatName('finally')) finalizer = { type: 'BlockStatement', body: this.block() };
                    return { type: 'TryStatement', block: { type: 'BlockStatement', body: tb }, handler: handler, finalizer: finalizer, loc: L(line) };
                }
                case 'class': this.unsupported('classes');
                    break;
                case 'with': this.unsupported('with statements');
                    break;
                case 'async': this.unsupported('async code');
                    break;
                }
            }
            var list = [];
            this.simpleStatementsInto(list);
            if (list.length === 1) return list[0];
            return { type: 'Many', list: list };
        },
        simpleStatement: function () {
            var t = this.peek(), line = t.line;
            if (t.t === 'NAME') {
                switch (t.v) {
                case 'pass': this.p++; return null;
                case 'break': this.p++; return { type: 'BreakStatement', loc: L(line) };
                case 'continue': this.p++; return { type: 'ContinueStatement', loc: L(line) };
                case 'return': {
                    this.p++;
                    var arg = (this.peek().t === 'NEWLINE' || this.isOp(';')) ? null : this.expressionList();
                    return { type: 'ReturnStatement', argument: arg, loc: L(line) };
                }
                case 'import': case 'from': case 'global': case 'nonlocal':
                    while (this.peek().t !== 'NEWLINE' && !this.isOp(';')) this.p++;
                    return null;
                case 'raise': {
                    this.p++;
                    var ex = this.peek().t === 'NEWLINE' ? lit('error') : this.expression();
                    if (ex.type === 'CallExpression' && ex.arguments.length === 1) ex = ex.arguments[0];
                    return { type: 'ThrowStatement', argument: ex, loc: L(line) };
                }
                case 'del': this.unsupported('del');
                    break;
                case 'assert': this.unsupported('assert');
                    break;
                case 'lambda': break;
                }
            }
            var e = this.expressionList();
            if (this.isOp('=')) {
                if (e.type === 'ArrayExpression' && e.tuple) this.unsupported('assigning several variables at once');
                this.p++;
                var rhs = this.expressionList();
                if (this.isOp('=')) this.unsupported('chained assignment');
                if (rhs.type === 'ArrayExpression' && rhs.tuple) this.unsupported('tuples');
                return { type: 'ExpressionStatement', expression: { type: 'AssignmentExpression', operator: '=', left: e, right: rhs }, loc: L(line), pyAssign: true };
            }
            var aug = ['+=', '-=', '*=', '/=', '%='];
            for (var k = 0; k < aug.length; k++) {
                if (this.isOp(aug[k])) {
                    this.p++;
                    return { type: 'ExpressionStatement', expression: { type: 'AssignmentExpression', operator: aug[k], left: e, right: this.expression() }, loc: L(line) };
                }
            }
            if (this.isOp('//=') || this.isOp('**=') || this.isOp(':')) this.unsupported('this assignment');
            return { type: 'ExpressionStatement', expression: e, loc: L(line) };
        },
        targetList: function () {
            var first = this.postfix();
            if (this.isOp(',')) {
                var list = [first];
                while (this.eatOp(',')) { if (this.isName('in')) break; list.push(this.postfix()); }
                return { type: 'ArrayExpression', elements: list, tuple: true };
            }
            return first;
        },
        expressionList: function () {
            var e = this.expression();
            if (this.isOp(',')) {
                var list = [e];
                while (this.eatOp(',')) {
                    if (this.peek().t === 'NEWLINE' || this.isOp('=') || this.isOp(')') || this.isOp(':')) break;
                    list.push(this.expression());
                }
                return { type: 'ArrayExpression', elements: list, tuple: true };
            }
            return e;
        },
        expression: function () {
            if (this.isName('lambda')) this.unsupported('lambda');
            var e = this.orExpr();
            if (this.isName('if')) {
                this.p++;
                var test = this.orExpr();
                if (!this.eatName('else')) this.fail('"else" expected');
                var alt = this.expression();
                return { type: 'ConditionalExpression', test: test, consequent: e, alternate: alt };
            }
            return e;
        },
        orExpr: function () {
            var e = this.andExpr();
            while (this.eatName('or')) e = { type: 'LogicalExpression', operator: '||', left: e, right: this.andExpr() };
            return e;
        },
        andExpr: function () {
            var e = this.notExpr();
            while (this.eatName('and')) e = { type: 'LogicalExpression', operator: '&&', left: e, right: this.notExpr() };
            return e;
        },
        notExpr: function () {
            if (this.eatName('not')) return { type: 'UnaryExpression', operator: '!', argument: this.notExpr(), prefix: true };
            return this.comparison();
        },
        comparison: function () {
            var e = this.arith(), n = 0;
            for (;;) {
                var op = null;
                var t = this.peek();
                if (t.t === 'OP' && ['==', '!=', '<', '>', '<=', '>='].indexOf(t.v) >= 0) { op = t.v; this.p++; }
                else if (this.isName('in')) { op = 'in'; this.p++; }
                else if (this.isName('not') && this.isName('in', 1)) { op = 'not in'; this.p += 2; }
                else if (this.isName('is')) { this.p++; op = this.eatName('not') ? 'is not' : 'is'; }
                if (!op) break;
                if (++n > 1) this.unsupported('chained comparisons (a < b < c)');
                var r = this.arith();
                if (op === 'in' || op === 'not in') e = { type: 'In', item: e, container: r, negate: op === 'not in' };
                else if (op === 'is' || op === 'is not') e = { type: 'BinaryExpression', operator: op === 'is' ? '===' : '!==', left: e, right: r };
                else e = { type: 'BinaryExpression', operator: op, left: e, right: r };
            }
            return e;
        },
        arith: function () {
            var e = this.term();
            for (;;) {
                if (this.isOp('+') || this.isOp('-')) {
                    var op = this.next().v;
                    e = { type: 'BinaryExpression', operator: op, left: e, right: this.term() };
                } else break;
            }
            return e;
        },
        term: function () {
            var e = this.factor();
            for (;;) {
                if (this.isOp('*') || this.isOp('/') || this.isOp('%') || this.isOp('//')) {
                    var op = this.next().v;
                    var r = this.factor();
                    if (op === '//') e = call(member(id('Math'), 'floor'), [{ type: 'BinaryExpression', operator: '/', left: e, right: r }]);
                    else if (op === '%' && (isStringish(e))) this.unsupported('%-formatting of strings (use an f-string)');
                    else e = { type: 'BinaryExpression', operator: op, left: e, right: r };
                } else break;
            }
            return e;
        },
        factor: function () {
            if (this.isOp('-') || this.isOp('+')) {
                var op = this.next().v;
                var a = this.factor();
                if (op === '-' && a.type === 'Literal' && typeof a.value === 'number') return lit(-a.value);
                return { type: 'UnaryExpression', operator: op, argument: a, prefix: true };
            }
            if (this.isOp('~')) this.unsupported('bit operators');
            return this.power();
        },
        power: function () {
            var e = this.postfix();
            if (this.eatOp('**')) e = call(member(id('Math'), 'pow'), [e, this.factor()]);
            return e;
        },
        postfix: function () {
            var e = this.atom();
            for (;;) {
                var line = this.peek().line;
                if (this.eatOp('.')) {
                    var n = this.next();
                    if (n.t !== 'NAME') this.fail('name expected after "."');
                    e = { type: 'MemberExpression', object: e, property: id(n.v, line), computed: false, loc: L(line) };
                } else if (this.isOp('(')) {
                    this.p++;
                    var args = [];
                    while (!this.isOp(')')) {
                        if (this.isOp('*') || this.isOp('**')) this.unsupported('*args in calls');
                        if (this.peek().t === 'NAME' && this.isOp('=', 1)) {
                            var kw = this.next().v;
                            this.p++;
                            var v = this.expression();
                            if (!(e.type === 'Identifier' && e.name === 'print' && (kw === 'sep' || kw === 'end'))) this.unsupported('keyword argument ' + kw + '=');
                            continue;
                        }
                        var a = this.expression();
                        if (this.isName('for')) this.unsupported('generator expressions');
                        args.push(a);
                        if (!this.eatOp(',')) break;
                    }
                    this.expectOp(')');
                    e = { type: 'CallExpression', callee: e, arguments: args, loc: L(line) };
                } else if (this.isOp('[')) {
                    this.p++;
                    var idx = null, sliceA = null, sliceB = null, isSlice = false;
                    if (!this.isOp(':')) idx = this.expression();
                    if (this.eatOp(':')) {
                        isSlice = true;
                        sliceA = idx;
                        if (!this.isOp(']')) sliceB = this.expression();
                        if (this.isOp(':')) this.unsupported('slices with a step');
                    }
                    this.expectOp(']');
                    if (isSlice) {
                        var sargs = [sliceA || lit(0)];
                        if (sliceB) sargs.push(sliceB);
                        e = call(member(e, 'slice'), sargs, line);
                    } else e = { type: 'MemberExpression', object: e, property: idx, computed: true, loc: L(line) };
                } else break;
            }
            return e;
        },
        atom: function () {
            var t = this.next(), line = t.line;
            if (t.t === 'NUM') return lit(t.v, line);
            if (t.t === 'STR') {
                var parts = [this.strParts(t)];
                while (this.peek().t === 'STR') parts.push(this.strParts(this.next()));
                var all = [];
                for (var i = 0; i < parts.length; i++) all = all.concat(parts[i]);
                var merged = [];
                for (var k = 0; k < all.length; k++) {
                    var last = merged[merged.length - 1];
                    if (all[k].type === 'Literal' && last && last.type === 'Literal' && typeof last.value === 'string') last.value += all[k].value;
                    else merged.push(all[k]);
                }
                if (merged.length === 0) return lit('', line);
                if (merged.length === 1 && merged[0].type === 'Literal') return merged[0];
                if (merged[0].type !== 'Literal' || typeof merged[0].value !== 'string') merged.unshift(lit(''));
                return { type: 'Concat', parts: merged };
            }
            if (t.t === 'NAME') {
                if (t.v === 'True') return lit(true, line);
                if (t.v === 'False') return lit(false, line);
                if (t.v === 'None') return lit(null, line);
                if (['lambda', 'yield', 'await'].indexOf(t.v) >= 0) this.unsupported(t.v);
                return id(t.v, line);
            }
            if (t.t === 'OP') {
                if (t.v === '(') {
                    if (this.eatOp(')')) return { type: 'ArrayExpression', elements: [], tuple: true };
                    var e = this.expression();
                    if (this.isName('for')) this.unsupported('generator expressions');
                    if (this.isOp(',')) {
                        var list = [e];
                        while (this.eatOp(',')) { if (this.isOp(')')) break; list.push(this.expression()); }
                        this.expectOp(')');
                        return { type: 'ArrayExpression', elements: list, tuple: true };
                    }
                    this.expectOp(')');
                    e.parens = true;
                    return e;
                }
                if (t.v === '[') {
                    var els = [];
                    while (!this.isOp(']')) {
                        els.push(this.expression());
                        if (this.isName('for')) this.unsupported('list comprehensions');
                        if (!this.eatOp(',')) break;
                    }
                    this.expectOp(']');
                    return { type: 'ArrayExpression', elements: els };
                }
                if (t.v === '{') {
                    var props = [];
                    while (!this.isOp('}')) {
                        var k2 = this.expression();
                        if (!this.eatOp(':')) this.unsupported('sets');
                        var v2 = this.expression();
                        if (this.isName('for')) this.unsupported('dict comprehensions');
                        props.push({ type: 'Property', key: k2, value: v2 });
                        if (!this.eatOp(',')) break;
                    }
                    this.expectOp('}');
                    return { type: 'ObjectExpression', properties: props };
                }
            }
            this.p--;
            this.fail('unexpected "' + (t.v === undefined ? t.t : t.v) + '"');
        },
        // f-strings become Concat parts; plain strings a Literal.
        strParts: function (t) {
            if (!t.f) return [lit(t.v, t.line)];
            var s = t.v, out = [], buf = '', i = 0;
            while (i < s.length) {
                var c = s[i];
                if (c === '{' && s[i + 1] === '{') { buf += '{'; i += 2; continue; }
                if (c === '}' && s[i + 1] === '}') { buf += '}'; i += 2; continue; }
                if (c === '{') {
                    var depth = 1, j = i + 1;
                    while (j < s.length && depth > 0) { if (s[j] === '{') depth++; else if (s[j] === '}') depth--; if (depth > 0) j++; }
                    var inner = s.substring(i + 1, j);
                    var spec = null, colon = inner.lastIndexOf(':');
                    if (colon > 0 && inner.indexOf('[') < 0 && inner.indexOf('(') < 0) { spec = inner.substring(colon + 1); inner = inner.substring(0, colon); }
                    else if (colon > 0 && /:[<>^]?[,]?\.?\d*[fdn%]?$/.test(inner)) { spec = inner.substring(colon + 1); inner = inner.substring(0, colon); }
                    if (buf) { out.push(lit(buf, t.line)); buf = ''; }
                    var sub = new PyParser(inner, this.known);
                    var ex = sub.expression();
                    if (spec !== null) ex = fmtSpec(ex, spec, this);
                    out.push(ex);
                    i = j + 1;
                    continue;
                }
                buf += c;
                i++;
            }
            if (buf) out.push(lit(buf, t.line));
            return out;
        }
    };

    // f"{x:.2f}" -> Format(x, "0.00"); f"{x:,.0f}" -> Format(x, "#,##0")
    function fmtSpec(ex, spec, parser) {
        var m = /^([<>^]?\d*)?(,)?(?:\.(\d+))?([fd%])?$/.exec(spec);
        if (!m || (m[1] && m[1] !== '')) parser.unsupported('format spec :' + spec);
        var dec = m[3] ? Number(m[3]) : (m[4] === 'd' ? 0 : null);
        var pat = (m[2] ? '#,##0' : '0') + (dec ? '.' + new Array(dec + 1).join('0') : '');
        if (m[4] === '%') pat += '%';
        if (dec === null && !m[2] && m[4] !== '%') return ex;
        return { type: 'Format', value: ex, pattern: pat };
    }

    function isStringish(n) { return n && ((n.type === 'Literal' && typeof n.value === 'string') || n.type === 'Concat'); }

    // -----------------------------------------------------------------------------------------
    // Raise: translator helpers and language idioms -> neutral nodes
    // -----------------------------------------------------------------------------------------
    var PRINT_CALLS = { 'print': 1, 'System.out.println': 1, 'System.out.print': 1, 'Console.WriteLine': 1, 'Console.Write': 1, 'Debug.Print': 1,
                        'console.log': 1, 'app.print': 1, 'app.log': 1, 'puts': 1 };

    function calleeName(c) {
        if (c.type === 'Identifier') return c.name;
        if (c.type === 'MemberExpression' && !c.computed) {
            var o = calleeName(c.object);
            return o ? o + '.' + c.property.name : null;
        }
        return null;
    }
    function isCall(n, name) { return n && n.type === 'CallExpression' && calleeName(n.callee) === name; }

    function Raiser(source, known) { this.source = source; this.known = known || {}; }
    // VBA functions return through their own name; the transpiler keeps that in __r_<name>.
    // "__r_f = v: return __r_f" becomes "return v"; any other use becomes a declared variable "result".
    function foldResultVar(body, fname) {
        var rv = '__r_' + fname;
        function isRv(x) { return x && x.type === 'Id' && x.name === rv; }
        function fold(list) {
            if (!list || !list.length) return list;
            var out = [];
            for (var i = 0; i < list.length; i++) {
                var st = list[i];
                if (st && st.type === 'Assign' && st.op === '=' && isRv(st.target) && list[i + 1] && list[i + 1].type === 'Return' && isRv(list[i + 1].value)) {
                    out.push({ type: 'Return', value: st.value, loc: st.loc });
                    i++;
                    continue;
                }
                if (st && typeof st === 'object') {
                    ['then', 'alt', 'body', 'cases', 'handler', 'finalizer', 'block'].forEach(function (k) {
                        if (Array.isArray(st[k])) st[k] = fold(st[k]);
                    });
                    if (Array.isArray(st.cases)) st.cases.forEach(function (c) { if (c && Array.isArray(c.body)) c.body = fold(c.body); });
                }
                out.push(st);
            }
            return out;
        }
        body = fold(body);
        var used = false;
        (function walk(x) {
            if (used || !x || typeof x !== 'object') return;
            if (x.type === 'Id' && x.name === rv) { used = true; return; }
            for (var k in x) if (k !== 'loc' && Object.prototype.hasOwnProperty.call(x, k)) walk(x[k]);
        })(body);
        if (!used) return body;
        (function rename(x) {
            if (!x || typeof x !== 'object') return;
            if (x.type === 'Id' && x.name === rv) x.name = 'result';
            for (var k in x) if (k !== 'loc' && Object.prototype.hasOwnProperty.call(x, k)) rename(x[k]);
        })(body);
        return [{ type: 'Var', name: 'result', init: null }].concat(body);
    }

    Raiser.prototype = {
        list: function (arr) {
            var out = [];
            for (var i = 0; i < arr.length; i++) {
                var r = this.stmt(arr[i]);
                if (r === null) continue;
                if (r.type === 'Many') Array.prototype.push.apply(out, r.list);
                else out.push(r);
            }
            return out;
        },
        block: function (b) {
            if (!b) return [];
            if (b.type === 'BlockStatement') return this.list(b.body);
            var r = this.stmt(b);
            return r ? (r.type === 'Many' ? r.list : [r]) : [];
        },
        stmt: function (s) {
            var self = this;
            switch (s.type) {
            case 'FunctionDeclaration':
                return { type: 'Function', name: s.id.name, params: s.params.map(function (p) { return p.type === 'AssignmentPattern' ? p.left.name : p.name; }),
                         body: foldResultVar(this.block(s.body), s.id.name), loc: s.loc };
            case 'VariableDeclaration': {
                var list = [];
                for (var i = 0; i < s.declarations.length; i++) {
                    var d = s.declarations[i];
                    if (/^__/.test(d.id.name)) continue;
                    list.push({ type: 'Var', name: d.id.name, init: d.init ? this.expr(d.init) : null, loc: s.loc });
                }
                return list.length === 1 ? list[0] : { type: 'Many', list: list };
            }
            case 'ExpressionStatement': {
                var e = s.expression;
                if (e.type === 'SequenceExpression') {
                    return { type: 'Many', list: e.expressions.map(function (x) { return self.stmt({ type: 'ExpressionStatement', expression: x, loc: s.loc }); }) };
                }
                if (e.type === 'Literal' && typeof e.value === 'string' && /^use strict$/.test(e.value)) return null;
                if (e.type === 'AssignmentExpression' && s.pyAssign && e.left.type === 'Identifier')
                    return { type: 'Assign', op: '=', target: this.expr(e.left), value: this.expr(e.right), loc: s.loc, maybeDecl: true };
                if (e.type === 'AssignmentExpression')
                    return { type: 'Assign', op: e.operator, target: this.expr(e.left), value: this.expr(e.right), loc: s.loc };
                if (e.type === 'UpdateExpression')
                    return { type: 'Assign', op: e.operator === '++' ? '+=' : '-=', target: this.expr(e.argument), value: { type: 'Lit', value: 1 }, loc: s.loc };
                var x = this.expr(e);
                if (x.type === 'Print' || x.type === 'Message') { x.loc = s.loc; return x; }
                return { type: 'Expr', expr: x, loc: s.loc };
            }
            case 'IfStatement':
                return { type: 'If', test: this.expr(s.test), then: this.block(s.consequent),
                         alt: s.alternate ? (s.alternate.type === 'IfStatement' ? [this.stmt(s.alternate)] : this.block(s.alternate)) : null,
                         elseIf: !!(s.alternate && s.alternate.type === 'IfStatement'), loc: s.loc };
            case 'ForRange':
                return { type: 'ForRange', name: s.id.name, from: this.expr(s.from), to: this.expr(s.to), step: s.step ? this.expr(s.step) : null,
                         inclusive: s.inclusive, body: this.block(s.body), loc: s.loc };
            case 'ForEach':
                return { type: 'ForEach', name: s.id.name, iter: this.expr(s.iter), body: this.block(s.body), loc: s.loc };
            case 'ForStatement': return this.forStmt(s);
            case 'ForInStatement':
                return { type: 'ForEach', name: s.left.type === 'VariableDeclaration' ? s.left.declarations[0].id.name : s.left.name,
                         iter: this.expr(call(member(id('Object'), 'keys'), [s.right])), body: this.block(s.body), loc: s.loc };
            case 'WhileStatement': return { type: 'While', test: this.expr(s.test), body: this.block(s.body), loc: s.loc };
            case 'DoWhileStatement': return { type: 'DoWhile', test: this.expr(s.test), body: this.block(s.body), loc: s.loc };
            case 'ReturnStatement': return { type: 'Return', value: s.argument ? this.expr(s.argument) : null, loc: s.loc };
            case 'BreakStatement': return { type: 'Break', loc: s.loc };
            case 'ContinueStatement': return { type: 'Continue', loc: s.loc };
            case 'ThrowStatement': {
                var a = s.argument;
                if (a.type === 'NewExpression' && a.arguments.length) a = a.arguments[0];
                return { type: 'Throw', value: this.expr(a), loc: s.loc };
            }
            case 'TryStatement':
                return { type: 'Try', body: this.block(s.block), param: s.handler && s.handler.param ? s.handler.param.name : 'e',
                         handler: s.handler ? this.block(s.handler.body) : null, finalizer: s.finalizer ? this.block(s.finalizer) : null, loc: s.loc };
            case 'SwitchStatement': {
                var cases = s.cases.map(function (c) {
                    var body = self.list(c.consequent);
                    if (body.length && body[body.length - 1].type === 'Break') body.pop();
                    return { test: c.test ? self.expr(c.test) : null, body: body };
                });
                // merge fall-through labels: case 1: case 2: ...
                var merged = [];
                var pending = [];
                for (var k = 0; k < cases.length; k++) {
                    pending.push(cases[k].test);
                    if (cases[k].body.length || k === cases.length - 1) { merged.push({ tests: pending, body: cases[k].body }); pending = []; }
                }
                return { type: 'Switch', disc: this.expr(s.discriminant), cases: merged, loc: s.loc };
            }
            case 'BlockStatement': return { type: 'Many', list: this.list(s.body) };
            case 'EmptyStatement': return null;
            case 'Unsupported': return { type: 'Unsupported', text: s.text, reason: s.reason, loc: s.loc };
            }
            return this.unsupportedStmt(s, s.type);
        },
        unsupportedStmt: function (s, why) {
            var text = s.start !== undefined && s.end !== undefined ? this.source.substring(s.start, s.end) : '';
            return { type: 'Unsupported', text: text, reason: why, loc: s.loc };
        },
        forStmt: function (s) {
            var self = this;
            // translator foreach: for (var x, __it = __iter(e); (x = __it.next()) !== __END; )
            if (s.init && s.init.type === 'VariableDeclaration' && s.test && s.test.type === 'BinaryExpression' &&
                s.test.right.type === 'Identifier' && s.test.right.name === '__END') {
                var decls = s.init.declarations;
                var itDecl = decls[decls.length - 1];
                if (itDecl.init && isCall(itDecl.init, '__iter'))
                    return { type: 'ForEach', name: decls[0].id.name, iter: this.expr(itDecl.init.arguments[0]), body: this.block(s.body), loc: s.loc };
            }
            // translator VBA For: for (var r = a, __e1 = b, __s1 = step; cond; r += __s1)
            if (s.init && s.init.type === 'VariableDeclaration' && s.init.declarations.length === 3 && /^__e\d+$/.test(s.init.declarations[1].id.name)) {
                var d = s.init.declarations;
                var step = this.expr(d[2].init);
                if (step.type === 'Lit' && step.value === 1) step = null;
                return { type: 'ForRange', name: d[0].id.name, from: this.expr(d[0].init), to: this.expr(d[1].init), step: step, inclusive: true,
                         body: this.block(s.body), loc: s.loc };
            }
            // classic counting loop: for (var i = a; i < b; i++)
            var v = null, from = null;
            if (s.init && s.init.type === 'VariableDeclaration' && s.init.declarations.length === 1 && s.init.declarations[0].init) {
                v = s.init.declarations[0].id.name; from = s.init.declarations[0].init;
            } else if (s.init && s.init.type === 'AssignmentExpression' && s.init.operator === '=' && s.init.left.type === 'Identifier') {
                v = s.init.left.name; from = s.init.right;
            }
            if (v && s.test && s.test.type === 'BinaryExpression' && s.test.left.type === 'Identifier' && s.test.left.name === v && s.update) {
                var u = s.update, stepVal = null;
                if (u.type === 'UpdateExpression' && u.argument.type === 'Identifier' && u.argument.name === v) stepVal = u.operator === '++' ? 1 : -1;
                else if (u.type === 'AssignmentExpression' && u.left.type === 'Identifier' && u.left.name === v && u.right.type === 'Literal' &&
                         typeof u.right.value === 'number') stepVal = u.operator === '+=' ? u.right.value : (u.operator === '-=' ? -u.right.value : null);
                var op = s.test.operator;
                // for (var i = 0; i < list.length; i++) { var x = list[i]; ... }  ->  for each x in list
                var body0 = s.body && s.body.type === 'BlockStatement' ? s.body.body : null;
                if (stepVal === 1 && op === '<' && from.type === 'Literal' && from.value === 0 && s.test.right.type === 'MemberExpression' &&
                    !s.test.right.computed && s.test.right.property.name === 'length' && s.test.right.object.type === 'Identifier' &&
                    body0 && body0.length && body0[0].type === 'VariableDeclaration' && body0[0].declarations.length === 1) {
                    var d0 = body0[0].declarations[0], listId = s.test.right.object.name;
                    if (d0.init && d0.init.type === 'MemberExpression' && d0.init.computed && d0.init.object.type === 'Identifier' &&
                        d0.init.object.name === listId && d0.init.property.type === 'Identifier' && d0.init.property.name === v) {
                        var rest = this.list(body0.slice(1));
                        if (!collectNames(rest, {})[v]) return { type: 'ForEach', name: d0.id.name, iter: { type: 'Id', name: listId }, body: rest, loc: s.loc };
                    }
                }
                if (stepVal !== null && ((stepVal > 0 && (op === '<' || op === '<=')) || (stepVal < 0 && (op === '>' || op === '>=')))) {
                    return { type: 'ForRange', name: v, from: this.expr(from), to: this.expr(s.test.right), step: stepVal === 1 ? null : { type: 'Lit', value: stepVal },
                             inclusive: op === '<=' || op === '>=', body: this.block(s.body), loc: s.loc };
                }
            }
            // anything else: init; while (test) { body; update }
            var out = [];
            if (s.init) out.push(this.stmt(s.init.type === 'VariableDeclaration' ? s.init : { type: 'ExpressionStatement', expression: s.init, loc: s.loc }));
            var body = this.block(s.body);
            if (containsContinue(body)) return this.unsupportedStmt(s, 'a for loop with continue');
            if (s.update) {
                var up = this.stmt({ type: 'ExpressionStatement', expression: s.update, loc: s.loc });
                if (up.type === 'Many') body = body.concat(up.list); else body.push(up);
            }
            out.push({ type: 'While', test: s.test ? this.expr(s.test) : { type: 'Lit', value: true }, body: body, loc: s.loc });
            return { type: 'Many', list: out.filter(function (x) { return x; }) };
        },
        expr: function (e) {
            var r = this.exprInner(e);
            if (e.parens || e.type === 'ParenthesizedExpression') r.parens = true;
            return r;
        },
        exprInner: function (e) {
            var self = this;
            switch (e.type) {
            case 'ParenthesizedExpression': return this.expr(e.expression);
            case 'Identifier':
                if (e.name === 'undefined') return { type: 'Lit', value: null };
                return { type: 'Id', name: e.name };
            case 'Literal':
                if (e.regex) throw new ConvertError('regular expressions');
                return { type: 'Lit', value: e.value };
            case 'Concat':
                return { type: 'Concat', parts: e.parts.map(function (p) { return self.expr(p); }) };
            case 'Format':
                return { type: 'Call', callee: { type: 'Id', name: 'Format' }, args: [this.expr(e.value), { type: 'Lit', value: e.pattern }] };
            case 'In':
                return { type: 'In', item: this.expr(e.item), container: this.expr(e.container), negate: e.negate };
            case 'ArrayExpression':
                if (e.tuple) throw new ConvertError('tuples');
                return { type: 'Array', items: e.elements.map(function (x) { return self.expr(x); }) };
            case 'ObjectExpression':
                return { type: 'Object', props: e.properties.map(function (p) {
                    var k = p.key.type === 'Identifier' ? p.key.name : p.key.value;
                    if (p.key.type !== 'Identifier' && p.key.type !== 'Literal') throw new ConvertError('computed object keys');
                    return { key: String(k), value: self.expr(p.value) };
                }) };
            case 'MemberExpression': {
                // Python's js.<name>: the JavaScript runtime name itself
                if (!e.computed && e.object.type === 'Identifier' && e.object.name === 'js' && this.source && this.source.python) return { type: 'Id', name: e.property.name };
                var obj = this.expr(e.object);
                if (!e.computed) {
                    var name = e.property.name;
                    if ((name === 'length' || ((name === 'Count' || name === 'Length') && !isExcelish(obj))) && !this.isApi(obj)) return { type: 'Len', value: obj };
                    return { type: 'Member', object: obj, name: name };
                }
                return { type: 'Index', object: obj, index: this.expr(e.property) };
            }
            case 'CallExpression': return this.callExpr(e);
            case 'NewExpression': {
                var cn = calleeName(e.callee);
                if (cn === 'Date' && e.arguments.length === 0) return { type: 'Call', callee: { type: 'Id', name: 'Now' }, args: [] };
                if (cn === 'Dictionary' || cn === '__Map' || cn === 'Object') return { type: 'Object', props: [] };
                if (cn === 'Array' && e.arguments.length === 0) return { type: 'Array', items: [] };
                throw new ConvertError('"new ' + cn + '"');
            }
            case 'UnaryExpression':
                if (e.operator === 'typeof' || e.operator === 'void' || e.operator === 'delete' || e.operator === '~') throw new ConvertError(e.operator);
                if (e.operator === '+') return { type: 'Cast', to: 'double', value: this.expr(e.argument) };
                return { type: 'Unary', op: e.operator, value: this.expr(e.argument) };
            case 'BinaryExpression': {
                var op = e.operator;
                if (op === 'instanceof' || op === 'in' || /^(<<|>>|>>>|&|\||\^)$/.test(op)) throw new ConvertError('operator ' + op);
                if (op === '===') op = '==';
                if (op === '!==') op = '!=';
                var l = this.expr(e.left), r = this.expr(e.right);
                // s.indexOf(x) >= 0  ->  In
                if ((op === '>=' || op === '!=' || op === '>' || op === '<' || op === '==') && l.type === 'Call' && l.callee.type === 'Member' &&
                    l.callee.name === 'indexOf' && l.args.length === 1 && r.type === 'Lit') {
                    if ((op === '>=' && r.value === 0) || (op === '!=' && r.value === -1) || (op === '>' && r.value === -1))
                        return { type: 'In', item: l.args[0], container: l.callee.object, negate: false };
                    if ((op === '<' && r.value === 0) || (op === '==' && r.value === -1))
                        return { type: 'In', item: l.args[0], container: l.callee.object, negate: true };
                }
                if (op === '+') return plusChain(l, r);
                return { type: 'Binary', op: op, left: l, right: r };
            }
            case 'LogicalExpression': return { type: 'Binary', op: e.operator, left: this.expr(e.left), right: this.expr(e.right) };
            case 'ConditionalExpression': return { type: 'Cond', test: this.expr(e.test), then: this.expr(e.consequent), other: this.expr(e.alternate) };
            case 'AssignmentExpression': throw new ConvertError('assignment inside an expression');
            case 'UpdateExpression': throw new ConvertError('++/-- inside an expression');
            case 'FunctionExpression': throw new ConvertError('function expressions');
            case 'ThisExpression': throw new ConvertError('"this"');
            case 'SequenceExpression': throw new ConvertError('comma expressions');
            }
            throw new ConvertError(e.type);
        },
        isApi: function (n) {
            // widgets and the built-in objects keep their own members (e.g. a widget's "Count")
            return n.type === 'Id' && (has(this.known, n.name) || /^(app|db|excel|analysis|report)$/.test(n.name));
        },
        callExpr: function (e) {
            var r = this.callExprInner(e);
            if (r.type === 'Cast' && r.value && r.value.type === 'Cast' && (r.value.to === 'string' || r.value.to === r.to)) r = { type: 'Cast', to: r.to, value: r.value.value };
            return r;
        },
        callExprInner: function (e) {
            var self = this;
            var name = calleeName(e.callee);
            if (name && /^js\./.test(name) && this.source && this.source.python) {
                name = name.substring(3);
                var stripJs = function (c) {
                    if (c.type === 'MemberExpression' && c.object.type === 'Identifier' && c.object.name === 'js') return { type: 'Identifier', name: c.property.name };
                    if (c.type === 'MemberExpression') return { type: 'MemberExpression', object: stripJs(c.object), property: c.property, computed: c.computed };
                    return c;
                };
                e = { type: 'CallExpression', callee: stripJs(e.callee), arguments: e.arguments, loc: e.loc };
            }
            var isRegexReplace = e.callee.type === 'MemberExpression' && e.arguments.length === 2 && e.arguments[0].type === 'Literal' && e.arguments[0].regex;
            var args = isRegexReplace ? [] : e.arguments.map(function (a) { return self.expr(a); });
            if (name === '__cat') return { type: 'Concat', parts: args };
            if (name === 'IIf' && args.length === 3) return { type: 'Cond', test: args[0], then: args[1], other: args[2] };
            if ((name === 'string.Join' || name === 'String.join') && args.length === 2) return { type: 'Join', list: unwrapMapStr(args[1]), sep: args[0] };
            if (name === 'string.Format' && args.length >= 1 && args[0].type === 'Lit' && typeof args[0].value === 'string') {
                var cf = formatToConcat(args[0].value, args.slice(1), /\{(\d+)(?::([^}]*))?\}/g);
                if (cf) return cf;
            }
            if (name === 'VBArray' || name === 'Array' || name === 'Arrays.asList' || name === 'List.of') return { type: 'Array', items: args };
            if ((name === 'MapOf' || name === 'mapOf') && args.length % 2 === 0 && args.every(function (a, i) { return i % 2 || (a.type === 'Lit' && typeof a.value === 'string'); })) {
                var props = [];
                for (var pi = 0; pi < args.length; pi += 2) props.push({ key: args[pi].value, value: args[pi + 1] });
                return { type: 'Object', props: props };
            }
            if (name === '__mapOf' && args.length === 1 && args[0].type === 'Array' &&
                args[0].items.every(function (p) { return p.type === 'Array' && p.items.length === 2 && p.items[0].type === 'Lit' && typeof p.items[0].value === 'string'; }))
                return { type: 'Object', props: args[0].items.map(function (p) { return { key: p.items[0].value, value: p.items[1] }; }) };
            if (name === '__cout') {
                if (args.length && args[args.length - 1].type === 'Lit' && args[args.length - 1].value === '\n') args.pop();
                return { type: 'Print', args: [{ type: 'Concat', parts: [{ type: 'Lit', value: '' }].concat(args) }] };
            }
            if (name === '__int') return { type: 'Cast', to: 'int', value: args[0] };
            if (name === '__str' || name === 'String' || name === 'CStr' || name === 'str' || name === 'Convert.ToString' || name === 'std.to_string' ||
                name === 'String.valueOf') return { type: 'Cast', to: 'string', value: args[0] };
            if (name === 'Number' || name === 'CDbl' || name === 'float' || name === 'parseFloat' || name === 'Convert.ToDouble' ||
                name === 'double.Parse' || name === 'Double.parseDouble' || name === 'std.stod') return { type: 'Cast', to: 'double', value: args[0] };
            if (name === 'CLng' || name === 'CInt' || name === 'int' || name === 'parseInt' || name === 'Convert.ToInt32' || name === 'int.Parse' ||
                name === 'Integer.parseInt' || name === 'std.stoi') return { type: 'Cast', to: 'int', value: args[0] };
            if (has(PRINT_CALLS, name)) return { type: 'Print', args: args };
            if ((name === 'MsgBox' && (args.length === 1 || (args.length >= 2 && args[1].type === 'Id' && /^vb(Information|Exclamation|Critical|OKOnly)$/.test(args[1].name)))) ||
                (name === 'MessageBox.Show' && args.length === 1) || name === 'app.message' || name === 'alert')
                return { type: 'Message', text: args[0], title: name === 'app.message' && args.length > 1 ? args[1] : (name === 'MsgBox' && args.length > 2 ? args[2] : null) };
            if (name === 'JOptionPane.showMessageDialog' && args.length >= 2) return { type: 'Message', text: args[1], title: args.length > 2 ? args[2] : null };
            if (name === 'len' || name === 'Len') return { type: 'Len', value: args[0] };
            if (name === 'Join' && args.length >= 1) return { type: 'Join', list: args[0], sep: args.length > 1 ? args[1] : { type: 'Lit', value: ' ' } };
            if (name === 'UCase') return mcall(args[0], 'toUpperCase', []);
            if (name === 'LCase') return mcall(args[0], 'toLowerCase', []);
            if (name === 'Trim') return mcall(args[0], 'trim', []);
            if (name === 'abs') return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: 'abs' }, args: args };
            if (name === 'round' && args.length === 1) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: 'round' }, args: args };
            if ((name === 'min' || name === 'max') && args.length >= 2) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: name }, args: args };
            if (e.callee.type === 'MemberExpression' && !e.callee.computed && e.callee.property.name === 'replace' && e.arguments.length === 2 &&
                e.arguments[0].type === 'Literal' && e.arguments[0].regex && e.arguments[0].regex.flags === 'g' &&
                /^(?:[^\\.*+?()[\]{}|^$]|\\[^A-Za-z0-9])+$/.test(e.arguments[0].regex.pattern)) {
                return { type: 'ReplaceAll', value: this.expr(e.callee.object), find: { type: 'Lit', value: e.arguments[0].regex.pattern.replace(/\\(.)/g, '$1') },
                         repl: this.expr(e.arguments[1]) };
            }
            if (name === 'Replace' && args.length === 3) return { type: 'ReplaceAll', value: args[0], find: args[1], repl: args[2] };
            if (e.callee.type === 'MemberExpression' && !e.callee.computed && e.callee.property.name === 'toLocaleString' && e.arguments.length === 0)
                return { type: 'Call', callee: { type: 'Id', name: 'Format' }, args: [this.expr(e.callee.object), { type: 'Lit', value: '#,##0' }] };
            if (e.callee.type === 'MemberExpression' && !e.callee.computed) {
                var obj = this.expr(e.callee.object), m = e.callee.property.name;
                var api = this.isApi(obj);
                if (!api) {
                    if ((m === 'size' || m === 'Count' || m === 'count' || m === 'length' || m === 'Length') && args.length === 0) return { type: 'Len', value: obj };
                    if (m === 'push' || m === 'push_back' || m === 'Add' || m === 'add' || (m === 'append' && this.source.python)) return mcall(obj, 'push', args);
                    if (m === 'upper' || m === 'ToUpper') return mcall(obj, 'toUpperCase', []);
                    if (m === 'lower' || m === 'ToLower') return mcall(obj, 'toLowerCase', []);
                    if (m === 'strip' || m === 'Trim') return mcall(obj, 'trim', []);
                    if (m === 'join' && obj.type === 'Lit' && typeof obj.value === 'string' && args.length === 1) return { type: 'Join', list: unwrapMapStr(args[0]), sep: obj };
                    if (m === 'format' && obj.type === 'Lit' && typeof obj.value === 'string' && this.source && this.source.python) {
                        var pf = formatToConcat(obj.value, args, /\{(\d*)(?::([^}]*))?\}/g);
                        if (pf) return pf;
                    }
                    if (m === 'join' && args.length <= 1) return { type: 'Join', list: obj, sep: args.length ? args[0] : { type: 'Lit', value: ',' } };
                    if (m === 'Contains' || m === 'contains' || m === 'includes') return { type: 'In', item: args[0], container: obj, negate: false };
                }
                return { type: 'Call', callee: { type: 'Member', object: obj, name: m }, args: args };
            }
            return { type: 'Call', callee: this.expr(e.callee), args: args };
        }
    };
    // a + b + "x" + c: everything from the first string on is concatenation (JavaScript rules)
    function plusChain(l, r) {
        var parts = [];
        (function flat(n) {
            if (n.type === 'Binary' && n.op === '+' && !n.parens) { flat(n.left); flat(n.right); }
            else if (n.type === 'Concat') parts.push.apply(parts, n.parts.length && parts.length === 0 ? n.parts : [n]);
            else parts.push(n);
        })({ type: 'Binary', op: '+', left: l, right: r });
        var firstStr = -1;
        for (var i = 0; i < parts.length; i++) if (isStrNode(parts[i])) { firstStr = i; break; }
        if (firstStr < 0) return { type: 'Binary', op: '+', left: l, right: r };
        var head = parts.slice(0, firstStr), rest = parts.slice(firstStr);
        if (head.length === 1) rest.unshift(head[0]);
        else if (head.length > 1) {
            var sum = head[0];
            for (var k = 1; k < head.length; k++) sum = { type: 'Binary', op: '+', left: sum, right: head[k] };
            rest.unshift(sum);
        }
        var out = [];
        rest.forEach(function (x) { if (x.type === 'Concat') out.push.apply(out, x.parts); else out.push(x); });
        return { type: 'Concat', parts: out };
    }
    function isStrNode(n) { return n && ((n.type === 'Lit' && typeof n.value === 'string') || n.type === 'Concat' || (n.type === 'Cast' && n.to === 'string')); }
    // map(str, list) -> list (Python's way of joining non-strings)
    function unwrapMapStr(n) {
        if (n.type === 'Call' && n.callee.type === 'Id' && n.callee.name === 'map' && n.args.length === 2 && n.args[0].type === 'Id' && n.args[0].name === 'str') return n.args[1];
        return n;
    }
    // "{:.1f}%".format(x), string.Format("{0:N1}", x) -> Concat with Format(x, "0.0")
    function formatToConcat(fmt, args, re) {
        var parts = [], last = 0, auto = 0, m;
        while ((m = re.exec(fmt))) {
            if (m.index > last) parts.push({ type: 'Lit', value: fmt.substring(last, m.index).replace(/\{\{/g, '{').replace(/\}\}/g, '}') });
            var idx = m[1] === '' || m[1] === undefined ? auto++ : Number(m[1]);
            if (idx >= args.length) return null;
            var spec = m[2], v = args[idx];
            if (spec) {
                var pm = /^(,)?(?:\.(\d+))?([fdN%])?$/.exec(spec) || /^([N])(\d)$/.exec(spec);
                if (!pm) return null;
                var dec, comma;
                if (pm[1] === 'N') { comma = true; dec = Number(pm[2]); }
                else { comma = !!pm[1] || pm[3] === 'N'; dec = pm[2] ? Number(pm[2]) : 0; }
                var pat = (comma ? '#,##0' : '0') + (dec ? '.' + new Array(dec + 1).join('0') : '');
                if (pm[3] === '%') { pat += '%'; }
                parts.push({ type: 'Call', callee: { type: 'Id', name: 'Format' }, args: [v, { type: 'Lit', value: pat }] });
            } else parts.push(v);
            last = re.lastIndex;
        }
        if (last < fmt.length) parts.push({ type: 'Lit', value: fmt.substring(last).replace(/\{\{/g, '{').replace(/\}\}/g, '}') });
        // placeholders this cannot express (alignment like {0,-6}): keep the original call
        for (var q = 0; q < parts.length; q++) if (parts[q].type === 'Lit' && /\{\d*[,:}]/.test(parts[q].value)) return null;
        if (parts.length === 1 && parts[0].type !== 'Lit') return parts[0];
        if (parts.length && parts[0].type !== 'Lit') parts.unshift({ type: 'Lit', value: '' });
        return { type: 'Concat', parts: parts };
    }
    function isExcelish(n) {
        return (n.type === 'Member' && /^(Rows|Columns|Cells|Sheets|Worksheets|Range|UsedRange)$/.test(n.name)) || n.type === 'Call' ||
            (n.type === 'Id' && /^(Rows|Columns|Cells|Sheets|Worksheets|ActiveSheet)$/.test(n.name));
    }
    function has(map, k) { return Object.prototype.hasOwnProperty.call(map, k); }
    function mcall(obj, m, args) { return { type: 'Call', callee: { type: 'Member', object: obj, name: m }, args: args }; }
    function containsContinue(list) {
        var found = false;
        (function walk(arr) {
            for (var i = 0; i < arr.length && !found; i++) {
                var s = arr[i];
                if (!s) continue;
                if (s.type === 'Continue') { found = true; return; }
                if (s.type === 'If') { walk(s.then); if (s.alt) walk(s.alt); }
                if (s.type === 'Try') { walk(s.body); if (s.handler) walk(s.handler); }
                if (s.type === 'Switch') s.cases.forEach(function (c) { walk(c.body); });
            }
        })(list);
        return found;
    }

    // -----------------------------------------------------------------------------------------
    // Back ends
    // -----------------------------------------------------------------------------------------
    var PREC = { '||': 2, '&&': 3, '==': 6, '!=': 6, '<': 7, '>': 7, '<=': 7, '>=': 7, '+': 9, '-': 9, '*': 10, '/': 10, '%': 10 };

    function Writer(lang, opts) {
        this.lang = lang;
        this.opts = opts || {};
        this.lines = [];
        this.warnings = [];
        this.comments = [];
        this.ci = 0;
        this.indentUnit = lang === 'python' ? '    ' : (lang === 'vba' ? '    ' : '    ');
        this.usesMath = false;
    }
    Writer.prototype = {
        commentPrefix: function () { return this.lang === 'python' ? '# ' : (this.lang === 'vba' ? "' " : '// '); },
        out: function (ind, text) { this.lines.push(new Array(ind + 1).join(this.indentUnit) + text); },
        // comments that come before the given source line
        flushComments: function (ind, beforeLine) {
            while (this.ci < this.comments.length && (beforeLine === undefined || this.comments[this.ci].line < beforeLine)) {
                var c = this.comments[this.ci++];
                var parts = String(c.text).split('\n');
                for (var i = 0; i < parts.length; i++) {
                    var t = parts[i].replace(/^\s*\*?\s?/, c.block ? '' : '').replace(/\s+$/, '');
                    if (!c.block) t = parts[i].replace(/^ /, '').replace(/\s+$/, '');
                    if (c.block && t === '') continue;
                    this.out(ind, (this.commentPrefix() + t).replace(/\s+$/, ''));
                }
            }
        },
        trailingComment: function (line) {
            if (this.ci < this.comments.length && this.comments[this.ci].line === line && this.comments[this.ci].endLine === line && !this.comments[this.ci].block) {
                var c = this.comments[this.ci];
                if (c.sameLineAsCode) {
                    this.ci++;
                    return '  ' + this.commentPrefix() + String(c.text).replace(/^ /, '').replace(/\s+$/, '');
                }
            }
            return '';
        },
        warn: function (msg, line) {
            var w = (line ? 'line ' + line + ': ' : '') + msg;
            if (this.warnings.indexOf(w) < 0) this.warnings.push(w);
        },
        todo: function (ind, text, reason, line) {
            this.warn('not converted (' + reason + '), kept as a comment', line);
            var lines = String(text || '').split('\n');
            this.out(ind, this.commentPrefix() + 'TODO convert by hand (' + reason + '):');
            for (var i = 0; i < lines.length; i++) this.out(ind, this.commentPrefix() + '    ' + lines[i].replace(/\s+$/, ''));
        }
    };

    function cap(s) { return s.charAt(0).toUpperCase() + s.substring(1); }

    // ---- string literals
    function jsStr(s) { return '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n').replace(/\r/g, '\\r').replace(/\t/g, '\\t') + '"'; }
    function pyStr(s) {
        s = String(s);
        var q = s.indexOf("'") >= 0 && s.indexOf('"') < 0 ? '"' : "'";
        return q + s.replace(/\\/g, '\\\\').replace(new RegExp(q, 'g'), '\\' + q).replace(/\n/g, '\\n').replace(/\r/g, '\\r').replace(/\t/g, '\\t') + q;
    }
    function vbaStr(s) {
        s = String(s);
        var parts = [], buf = '';
        for (var i = 0; i < s.length; i++) {
            var c = s[i];
            var special = c === '\n' ? 'vbLf' : c === '\r' ? 'vbCr' : c === '\t' ? 'vbTab' : null;
            if (special) {
                if (s.substr(i, 2) === '\r\n') { special = 'vbCrLf'; i++; }
                if (buf) parts.push('"' + buf.replace(/"/g, '""') + '"');
                buf = '';
                parts.push(special);
            } else buf += c;
        }
        if (buf || parts.length === 0) parts.push('"' + buf.replace(/"/g, '""') + '"');
        return parts.join(' & ');
    }

    // ---- shared expression writer (language differences are switched on w.lang)
    function E(w, n, prec) {
        prec = prec || 0;
        var L = w.lang;
        var s, p;
        switch (n.type) {
        case 'Id': return idName(w, n.name);
        case 'Lit': {
            var v = n.value;
            if (v === null) return L === 'python' ? 'None' : L === 'vba' ? 'Nothing' : L === 'cpp' ? 'nullptr' : 'null';
            if (v === true) return L === 'python' ? 'True' : L === 'vba' ? 'True' : 'true';
            if (v === false) return L === 'python' ? 'False' : L === 'vba' ? 'False' : 'false';
            if (typeof v === 'number') return (v < 0 && prec > 11) ? '(' + String(v) + ')' : String(v);
            return L === 'python' ? pyStr(v) : L === 'vba' ? (prec > 8 && /[\n\r\t]/.test(v) ? '(' + vbaStr(v) + ')' : vbaStr(v)) : jsStr(v);
        }
        case 'Concat': {
            var parts = n.parts.filter(function (x) { return !(x.type === 'Lit' && x.value === ''); })
                .map(function (x) { return x.type === 'Cast' && x.to === 'string' ? x.value : x; });
            if (parts.length === 0) return E(w, { type: 'Lit', value: '' }, prec);
            if (L === 'vba') { s = parts.map(function (x) { return E(w, x, x.type === 'Lit' ? 8 : 9); }).join(' & '); p = 8; }
            else if (L === 'python') {
                s = parts.map(function (x, i) {
                    if (isStr(x)) return E(w, x, 9);
                    return 'str(' + E(w, x, 0) + ')';
                }).join(' + ');
                p = 9;
            } else {
                // C-family: make sure the first operand is a string so "+" concatenates
                var first = isStr(parts[0]) || (parts.length > 1 && isStr(parts[1]));
                var items = parts.map(function (x, i) { return E(w, x, i === 0 ? 9 : 10); });
                if (!first) items.unshift(L === 'cpp' ? 'string("")' : '""');
                s = items.join(' + ');
                p = 9;
            }
            return prec > p ? '(' + s + ')' : s;
        }
        case 'Binary': {
            var op = n.op, pp = PREC[op];
            var lop = op;
            // string concatenation with "+" stays "+" (VBA: "&" when one side is a string)
            if (L === 'vba') lop = { '||': 'Or', '&&': 'And', '==': '=', '!=': '<>', '%': 'Mod' }[op] || op;
            if (L === 'vba' && op === '+' && (isStr(n.left) || isStr(n.right))) { lop = '&'; pp = 8; }
            if (L === 'python') {
                lop = { '||': 'or', '&&': 'and' }[op] || op;
                if ((op === '==' || op === '!=') && (isNull(n.left) || isNull(n.right))) {
                    var a = isNull(n.left) ? n.right : n.left;
                    s = E(w, a, 7) + (op === '==' ? ' is None' : ' is not None');
                    return prec > 6 ? '(' + s + ')' : s;
                }
                if (op === '+' && (isStr(n.left) !== isStr(n.right))) {
                    return E(w, { type: 'Concat', parts: [n.left, n.right] }, prec);
                }
            }
            if (L === 'vba' && (op === '==' || op === '!=') && (isNull(n.left) || isNull(n.right))) {
                var b = isNull(n.left) ? n.right : n.left;
                s = (op === '==' ? '' : 'Not ') + 'IsNull(' + E(w, b, 0) + ')';
                return prec > 4 ? '(' + s + ')' : s;
            }
            var ls = E(w, n.left, pp), rs = E(w, n.right, pp + 1);
            if ((L === 'python' || L === 'vba') && n.left.type === 'Unary' && n.left.op === '!') ls = '(' + ls + ')';
            if ((L === 'python' || L === 'vba') && n.right.type === 'Unary' && n.right.op === '!') rs = '(' + rs + ')';
            s = ls + ' ' + lop + ' ' + rs;
            return prec > pp ? '(' + s + ')' : s;
        }
        case 'Unary': {
            if (n.op === '!') {
                s = (L === 'python' ? 'not ' : L === 'vba' ? 'Not ' : '!') + E(w, n.value, L === 'python' || L === 'vba' ? 5 : 12);
                return prec > (L === 'python' || L === 'vba' ? 4 : 12) ? '(' + s + ')' : s;
            }
            s = n.op + E(w, n.value, 12);
            return prec > 12 ? '(' + s + ')' : s;
        }
        case 'Cond': {
            if (L === 'vba') return 'IIf(' + E(w, n.test, 0) + ', ' + E(w, n.then, 0) + ', ' + E(w, n.other, 0) + ')';
            if (L === 'python') s = E(w, n.then, 2) + ' if ' + E(w, n.test, 2) + ' else ' + E(w, n.other, 1);
            else s = E(w, n.test, 2) + ' ? ' + E(w, n.then, 1) + ' : ' + E(w, n.other, 1);
            return prec > 1 ? '(' + s + ')' : s;
        }
        case 'Member': return E(w, n.object, 13) + (L === 'cpp' && w.opts.arrowFor && w.opts.arrowFor[rootName(n.object)] && n.object.type === 'Id' ? '->' : '.') + n.name;
        case 'Index':
            if (L === 'vba') return E(w, n.object, 13) + '(' + E(w, n.index, 0) + ')';
            return E(w, n.object, 13) + '[' + E(w, n.index, 0) + ']';
        case 'Array': {
            var aind = w.exprIndent || '';
            var amulti = n.items.length > 1 && n.items.some(function (x) { return x.type === 'Object'; }) && L !== 'vba';
            var asaved = w.exprIndent;
            if (amulti) w.exprIndent = aind + w.indentUnit;
            var items = n.items.map(function (x) { return E(w, x, 0); }).join(amulti ? ',\n' + aind + w.indentUnit : ', ');
            w.exprIndent = asaved;
            if (amulti) {
                var open = L === 'csharp' ? 'new List<object> {' : L === 'java' ? 'Arrays.asList(' : L === 'cpp' ? 'vector<QVariant>{' : '[';
                var close = L === 'csharp' || L === 'cpp' ? '}' : L === 'java' ? ')' : ']';
                return open + '\n' + aind + w.indentUnit + items + '\n' + aind + close;
            }
            if (L === 'vba') return 'Array(' + items + ')';
            if (L === 'csharp') return 'new List<object> { ' + items + ' }';
            if (L === 'java') return 'Arrays.asList(' + items + ')';
            if (L === 'cpp') return 'vector<QVariant>{ ' + items + ' }';
            return '[' + items + ']';
        }
        case 'Object': {
            if (n.props.length === 0) {
                if (L === 'python') return '{}';
                if (L === 'vba') return 'CreateObject("Scripting.Dictionary")';
                if (L === 'csharp') return 'new Dictionary<string, object>()';
                if (L === 'java') return 'new HashMap<String, Object>()';
                if (L === 'cpp') return 'map<string, QVariant>()';
                return '{}';
            }
            var ind = w.exprIndent || '';
            var multi = n.props.length > 3 || n.props.some(function (x) { return x.value.type === 'Array' || x.value.type === 'Object'; });
            var nl = multi ? '\n' + ind + w.indentUnit : ' ';
            var end = multi ? '\n' + ind : ' ';
            var saved = w.exprIndent;
            w.exprIndent = ind + w.indentUnit;
            var out;
            if (L === 'python') out = '{' + nl.replace(/^ $/, '') + n.props.map(function (x) { return pyStr(x.key) + ': ' + E(w, x.value, 0); }).join(',' + nl) + end.replace(/^ $/, '') + '}';
            else if (L === 'javascript') out = '{' + nl + n.props.map(function (x) { return (/^[A-Za-z_$][\w$]*$/.test(x.key) ? x.key : jsStr(x.key)) + ': ' + E(w, x.value, 0); }).join(',' + nl) + end + '}';
            else if (L === 'vba') out = 'MapOf(' + n.props.map(function (x) { return vbaStr(x.key) + ', ' + E(w, x.value, 0); }).join(', ') + ')';
            else if (L === 'csharp') out = 'new Dictionary<string, object> {' + nl + n.props.map(function (x) { return '{ ' + jsStr(x.key) + ', ' + E(w, x.value, 0) + ' }'; }).join(',' + nl) + end + '}';
            else if (L === 'java') out = 'mapOf(' + n.props.map(function (x) { return jsStr(x.key) + ', ' + E(w, x.value, 0); }).join(', ') + ')';
            else out = 'map<string, QVariant>{' + nl + n.props.map(function (x) { return '{ ' + jsStr(x.key) + ', ' + E(w, x.value, 0) + ' }'; }).join(',' + nl) + end + '}';
            w.exprIndent = saved;
            return out;
        }
        case 'Len': {
            if (L === 'python') return 'len(' + E(w, n.value, 0) + ')';
            if (L === 'vba') return isStr(n.value) ? 'Len(' + E(w, n.value, 0) + ')' : E(w, n.value, 13) + '.Count';
            if (L === 'csharp') return E(w, n.value, 13) + '.Count';
            if (L === 'java' || L === 'cpp') return E(w, n.value, 13) + '.size()';
            return E(w, n.value, 13) + '.length';
        }
        case 'Join': {
            if (L === 'python') return E(w, n.sep, 13) + '.join(map(str, ' + E(w, n.list, 0) + '))';
            if (L === 'vba') return 'Join(' + E(w, n.list, 0) + ', ' + E(w, n.sep, 0) + ')';
            if (L === 'csharp') return 'string.Join(' + E(w, n.sep, 0) + ', ' + E(w, n.list, 0) + ')';
            if (L === 'java') return 'String.join(' + E(w, n.sep, 0) + ', ' + E(w, n.list, 0) + ')';
            return E(w, n.list, 13) + '.join(' + E(w, n.sep, 0) + ')';
        }
        case 'In': {
            var c = n.container, it = n.item;
            if (L === 'python') s = E(w, it, 8) + (n.negate ? ' not in ' : ' in ') + E(w, c, 8);
            else if (L === 'vba') s = (n.negate ? 'InStr(' : 'InStr(') + E(w, c, 0) + ', ' + E(w, it, 0) + (n.negate ? ') = 0' : ') > 0');
            else if (L === 'csharp' || L === 'java') s = (n.negate ? '!' : '') + E(w, c, 13) + (L === 'csharp' ? '.Contains(' : '.contains(') + E(w, it, 0) + ')';
            else s = E(w, c, 13) + '.indexOf(' + E(w, it, 0) + ')' + (n.negate ? ' < 0' : ' >= 0');
            return prec > 6 ? '(' + s + ')' : s;
        }
        case 'Cast': {
            var v2 = E(w, n.value, 0);
            if (n.to === 'string') return L === 'python' ? 'str(' + v2 + ')' : L === 'vba' ? 'CStr(' + v2 + ')' : L === 'csharp' ? 'Convert.ToString(' + v2 + ')' :
                L === 'java' ? 'String.valueOf(' + v2 + ')' : L === 'cpp' ? 'std::to_string(' + v2 + ')' : 'String(' + v2 + ')';
            if (n.to === 'int') return L === 'python' ? 'int(' + v2 + ')' : L === 'vba' ? 'Fix(' + v2 + ')' : L === 'csharp' ? '(int)' + castOperand(w, n.value) :
                L === 'java' ? '(int) ' + castOperand(w, n.value) : L === 'cpp' ? '(int)' + castOperand(w, n.value) : 'parseInt(' + v2 + ', 10)';
            return L === 'python' ? 'float(' + v2 + ')' : L === 'vba' ? 'CDbl(' + v2 + ')' : L === 'csharp' ? 'Convert.ToDouble(' + v2 + ')' :
                L === 'java' ? 'Double.parseDouble(String.valueOf(' + v2 + '))' : L === 'cpp' ? '(double)' + castOperand(w, n.value) : 'Number(' + v2 + ')';
        }
        case 'Call': return callStr(w, n, false);
        case 'ReplaceAll': {
            var a1 = E(w, n.find, 0), a2 = E(w, n.repl, 0);
            if (L === 'python') return E(w, n.value, 13) + '.replace(' + a1 + ', ' + a2 + ')';
            if (L === 'csharp') return E(w, n.value, 13) + '.Replace(' + a1 + ', ' + a2 + ')';
            if (L === 'java') return E(w, n.value, 13) + '.replace(' + a1 + ', ' + a2 + ')';
            if (L === 'javascript') return E(w, n.value, 13) + '.split(' + a1 + ').join(' + a2 + ')';
            return 'Replace(' + E(w, n.value, 0) + ', ' + a1 + ', ' + a2 + ')';
        }
        }
        throw new ConvertError('cannot write ' + n.type);
    }
    // (int)x, (int)(a.b(c)): the translators cast a simple name directly, anything else in parentheses
    function castOperand(w, v) {
        var t = E(w, v, 13);
        return (v.type === 'Id' || v.type === 'Lit') ? t : '(' + t + ')';
    }
    function rootName(n) { while (n && n.type === 'Member') n = n.object; return n && n.type === 'Id' ? n.name : null; }
    function isStr(n) {
        return !!n && ((n.type === 'Lit' && typeof n.value === 'string') || n.type === 'Concat' || (n.type === 'Cast' && n.to === 'string') || n.type === 'Join' ||
            n.type === 'ReplaceAll' || (n.type === 'Cond' && isStr(n.then) && isStr(n.other)) ||
            (n.type === 'Call' && n.callee.type === 'Id' && /^(Format|Join|Left|Right|Mid|UCase|LCase|Trim|CStr)$/.test(n.callee.name)) ||
            (n.type === 'Call' && n.callee.type === 'Member' && /^(toUpperCase|toLowerCase|trim|substring|substr|toFixed)$/.test(n.callee.name)));
    }
    function isNull(n) { return n && n.type === 'Lit' && n.value === null; }

    var VBA_JS_GLOBALS = ['Format', 'Left', 'Right', 'Mid', 'InStr', 'Replace', 'Split', 'IsNumeric', 'IsEmpty', 'IsNull', 'Nz', 'Round', 'Now', 'Date',
        'Year', 'Month', 'Day', 'DateAdd', 'DateDiff', 'Worksheets', 'Sheets', 'Range', 'Cells', 'ActiveSheet', 'FormatNumber', 'FormatCurrency', 'Val'];

    function idName(w, name) {
        var L = w.lang;
        if (L === 'python') {
            if (name === 'Math') { w.usesMath = true; return 'math'; }
            if (has(w.opts.jsGlobals, name) && !has(w.opts.pyFunctions, name) && !has(w.opts.known, name) && !(w.locals && has(w.locals, name))) {
                w.warn(name + ' comes from the JavaScript runtime: Python reaches it as js.' + name);
                return 'js.' + name;
            }
        }
        return name;
    }

    var PY_METHODS = { toUpperCase: 'upper', toLowerCase: 'lower', trim: 'strip', push: 'append' };
    var CS_METHODS = { toUpperCase: 'ToUpper', toLowerCase: 'ToLower', trim: 'Trim', push: 'Add' };
    var JAVA_METHODS = { toUpperCase: 'toUpperCase', toLowerCase: 'toLowerCase', trim: 'trim', push: 'add' };
    var CPP_METHODS = { push: 'push_back' };
    var VBA_METHODS = { push: 'Add' };
    var MATH_PY = { floor: 'math.floor', ceil: 'math.ceil', sqrt: 'math.sqrt', abs: 'abs', round: 'round', max: 'max', min: 'min', pow: 'math.pow' };
    var MATH_VBA = { floor: 'Int', abs: 'Abs', round: 'Round', sqrt: 'Sqr', max: 'Application.Max', min: 'Application.Min' };
    var MATH_CS = { floor: 'Math.Floor', ceil: 'Math.Ceiling', abs: 'Math.Abs', round: 'Math.Round', sqrt: 'Math.Sqrt', max: 'Math.Max', min: 'Math.Min', pow: 'Math.Pow' };

    function callStr(w, n, statement) {
        var L = w.lang, args = n.args, c = n.callee;
        var argStr = function () { return args.map(function (a) { return E(w, a, 0); }).join(', '); };
        // Math.*
        if (c.type === 'Member' && c.object.type === 'Id' && c.object.name === 'Math') {
            var mm = c.name;
            if (L === 'python' && has(MATH_PY, mm)) { if (/^math\./.test(MATH_PY[mm])) w.usesMath = true; return MATH_PY[mm] + '(' + argStr() + ')'; }
            if (L === 'vba' && has(MATH_VBA, mm)) return MATH_VBA[mm] + '(' + argStr() + ')';
            if (L === 'vba' && mm === 'pow') return '(' + E(w, args[0], 13) + ' ^ ' + E(w, args[1], 13) + ')';
            if (L === 'csharp' && has(MATH_CS, mm)) return MATH_CS[mm] + '(' + argStr() + ')';
            if (L === 'cpp' && /^(floor|ceil|sqrt|pow|round|abs|max|min)$/.test(mm)) return 'std::' + (mm === 'abs' ? 'fabs' : mm) + '(' + argStr() + ')';
        }
        if (c.type === 'Member') {
            var obj = c.object, m = c.name;
            var api = obj.type === 'Id' && (has(w.opts.known, obj.name) || /^(app|db|excel|analysis|report)$/.test(obj.name));
            if (!api) {
                var map = L === 'python' ? PY_METHODS : L === 'csharp' ? CS_METHODS : L === 'java' ? JAVA_METHODS : L === 'cpp' ? CPP_METHODS : L === 'vba' ? VBA_METHODS : {};
                if (has(map, m)) m = map[m];
                if (L === 'vba' && (m === 'toUpperCase' || m === 'toLowerCase' || m === 'trim')) return { toUpperCase: 'UCase', toLowerCase: 'LCase', trim: 'Trim' }[m] + '(' + E(w, obj, 0) + ')';
                if (L === 'python' && m === 'slice') return E(w, obj, 13) + '[' + (args[0] ? E(w, args[0], 0) : '') + ':' + (args[1] ? E(w, args[1], 0) : '') + ']';
            }
            var target = E(w, obj, 13) + (L === 'cpp' && w.opts.arrowFor && obj.type === 'Id' && w.opts.arrowFor[obj.name] ? '->' : '.') + m;
            if (L === 'vba' && statement) return vbaStatementCall(target, args.length ? argStr() : '');
            return target + '(' + argStr() + ')';
        }
        var fname = c.type === 'Id' ? c.name : E(w, c, 13);
        if (L === 'python' && c.type === 'Id') {
            if (fname === 'Format' && args.length === 2 && args[1].type === 'Lit') {
                var f = pyFormat(String(args[1].value));
                if (f) return f.replace('{0}', E(w, args[0], 0));
            }
            if (fname === 'IIf' && args.length === 3) return E(w, { type: 'Cond', test: args[0], then: args[1], other: args[2] }, 0);
            if (!has(w.opts.pyFunctions, fname) && has(w.opts.jsGlobals, fname) && !(w.locals && has(w.locals, fname))) {
                w.warn(fname + '() comes from the JavaScript runtime: Python calls it as js.' + fname + '()');
                return 'js.' + fname + '(' + argStr() + ')';
            }
        }
        if (L === 'vba' && statement) return vbaStatementCall(fname, args.length ? argStr() : '');
        if (L === 'vba' && args.length === 0 && /^(Now|Date|Time|Timer)$/.test(fname)) return fname;
        return fname + '(' + argStr() + ')';
    }

    // VBA calls a Sub without parentheses; "Call" keeps an argument list that starts with "(" unambiguous
    function vbaStatementCall(target, args) {
        if (!args) return target;
        if (args.charAt(0) === '(') return 'Call ' + target + '(' + args + ')';
        return target + ' ' + args;
    }

    // Excel number formats -> Python format expressions
    function pyFormat(pat) {
        var m = /^(#,##)?0(?:\.(0+))?(%)?$/.exec(pat);
        if (!m) return null;
        var dec = m[2] ? m[2].length : 0;
        if (m[3]) return "'{:" + (m[1] ? ',' : '') + '.' + dec + "f}%'.format(({0}) * 100)";
        return "'{:" + (m[1] ? ',' : '') + '.' + dec + "f}'.format({0})";
    }

    // ---- statements
    function writeBody(w, list, ind, ctx) {
        for (var i = 0; i < list.length; i++) writeStmt(w, list[i], ind, ctx, i === list.length - 1);
    }

    function lineOf(s) { return s && s.loc && s.loc.start ? s.loc.start.line : undefined; }

    function writeStmt(w, s, ind, ctx, isLast) {
        var line = lineOf(s);
        if (line) w.flushComments(ind, line);
        w.exprIndent = new Array(ind + 1).join(w.indentUnit);
        try {
            writeStmtInner(w, s, ind, ctx, isLast);
        } catch (e) {
            if (!(e instanceof ConvertError)) throw e;
            w.todo(ind, ctx.sourceLines ? ctx.sourceLines.slice((line || 1) - 1, s.loc && s.loc.end ? s.loc.end.line : line).join('\n') : '', e.message, line);
        }
    }

    function simpleStmt(w, s, ind, text, ctx) {
        var L = w.lang;
        var t = text + (L === 'python' || L === 'vba' ? '' : ';');
        w.out(ind, t + w.trailingComment(lineOf(s)));
    }

    function exprStmtText(w, x) {
        if (x.type === 'Call') return callStr(w, x, true);
        return E(w, x, 0);
    }

    function writeStmtInner(w, s, ind, ctx, isLast) {
        var L = w.lang, U = w.indentUnit;
        var C = L !== 'python' && L !== 'vba';
        switch (s.type) {
        case 'Unsupported': w.todo(ind, s.text, s.reason, lineOf(s)); return;
        case 'Var':
        case 'Assign': {
            var name = s.type === 'Var' ? s.name : (s.target.type === 'Id' ? s.target.name : null);
            var isDecl = s.type === 'Var' || (s.maybeDecl && name && !has(ctx.declared, name) && !has(ctx.globals, name) && !has(w.opts.known, name));
            var value = s.type === 'Var' ? s.init : s.value;
            var op = s.type === 'Var' ? '=' : s.op;
            if (s.type === 'Var' && (!value || isNull(value)) && ctx.depth > 0 && L !== 'vba') {
                ctx.pending[name] = true;   // declared where it is first assigned
                return;
            }
            if (s.type === 'Assign' && op === '=' && name && has(ctx.pending, name) && !has(ctx.declared, name)) {
                delete ctx.pending[name];
                isDecl = true;
            }
            if (isDecl && name) {
                var first = !ctx.declared[name];
                ctx.declared[name] = true;
                if (L === 'python') {
                    if (s.type === 'Var' && (!value || isNull(value)) && ctx.depth > 0) return;   // declared on first assignment
                    simpleStmt(w, s, ind, name + ' = ' + (value ? E(w, value, 0) : 'None'), ctx);
                    return;
                }
                if (L === 'vba') {
                    if (first && !ctx.params[name]) w.out(ind, 'Dim ' + name);
                    if (value) w.out(ind, (isObjectish(value) ? 'Set ' : '') + name + ' = ' + E(w, value, 0) + w.trailingComment(lineOf(s)));
                    return;
                }
                var kw = L === 'csharp' ? 'var' : L === 'java' ? 'var' : L === 'cpp' ? 'auto' : 'var';
                if (!value) {
                    var dflt = L === 'csharp' ? 'object ' + name + ' = null' : L === 'java' ? 'Object ' + name + ' = null' : L === 'cpp' ? 'QVariant ' + name : 'var ' + name;
                    simpleStmt(w, s, ind, first ? dflt : name + ' = ' + (L === 'cpp' ? 'QVariant()' : 'null'), ctx);
                    return;
                }
                simpleStmt(w, s, ind, (first ? kw + ' ' : '') + name + ' = ' + E(w, value, 0), ctx);
                return;
            }
            var tgt = E(w, s.target, 0);
            if (L === 'vba' && op !== '=') {
                var bop = op.charAt(0);
                var rhs = { type: 'Binary', op: bop, left: s.target, right: value };
                if (bop === '+' && (isStr(value) || isStr(s.target))) rhs = { type: 'Concat', parts: [s.target, value] };
                w.out(ind, tgt + ' = ' + E(w, rhs, 0) + w.trailingComment(lineOf(s)));
                return;
            }
            if (L === 'python' && op === '+=' && isStr(value) && value.type !== 'Concat') { simpleStmt(w, s, ind, tgt + ' += ' + E(w, value, 0), ctx); return; }
            if (L === 'python' && op === '+=' && value.type === 'Concat') { simpleStmt(w, s, ind, tgt + ' += ' + E(w, value, 0), ctx); return; }
            if (L === 'vba' && isObjectish(value)) { w.out(ind, 'Set ' + tgt + ' = ' + E(w, value, 0) + w.trailingComment(lineOf(s))); return; }
            simpleStmt(w, s, ind, tgt + ' ' + op + ' ' + E(w, value, 0), ctx);
            return;
        }
        case 'Expr': simpleStmt(w, s, ind, exprStmtText(w, s.expr), ctx); return;
        case 'Print': {
            var a = s.args.length === 1 ? s.args[0] : { type: 'Concat', parts: joinWithSpaces(s.args) };
            if (s.args.length === 0) a = { type: 'Lit', value: '' };
            var txt = E(w, a, 0);
            var line = L === 'python' ? 'print(' + (a.type === 'Concat' ? s.args.map(function (x) { return E(w, x, 0); }).join(', ') : txt) + ')' :
                L === 'vba' ? 'Debug.Print ' + txt : L === 'csharp' ? 'Console.WriteLine(' + txt + ')' : L === 'java' ? 'System.out.println(' + txt + ')' :
                L === 'cpp' ? 'cout << ' + (a.type === 'Concat' ? a.parts.filter(function (x) { return !(x.type === 'Lit' && x.value === ''); }).map(function (x) { return E(w, x, 10); }).join(' << ') : E(w, a, 10)) + ' << endl' :
                'print(' + txt + ')';
            simpleStmt(w, s, ind, line, ctx);
            return;
        }
        case 'Message': {
            var m = E(w, s.text, 0), t = s.title ? E(w, s.title, 0) : null;
            var line2 = L === 'vba' ? vbaStatementCall('MsgBox', m + (t ? ', vbInformation, ' + t : '')) :
                L === 'csharp' ? 'MessageBox.Show(' + m + (t ? ', ' + t : '') + ')' :
                L === 'java' ? 'JOptionPane.showMessageDialog(null, ' + m + (t ? ', ' + t + ', JOptionPane.INFORMATION_MESSAGE' : '') + ')' :
                'app.message(' + m + (t ? ', ' + t : '') + ')';
            simpleStmt(w, s, ind, line2, ctx);
            return;
        }
        case 'If': {
            var first2 = true, cur = s;
            for (;;) {
                var cond = E(w, cur.test, 0);
                if (L === 'python') w.out(ind, (first2 ? 'if ' : 'elif ') + cond + ':');
                else if (L === 'vba') w.out(ind, (first2 ? 'If ' : 'ElseIf ') + cond + ' Then');
                else w.out(ind, (first2 ? 'if (' : '} else if (') + cond + ') {');
                writeBlock(w, cur.then, ind + 1, ctx);
                first2 = false;
                if (cur.alt && cur.elseIf && cur.alt.length === 1 && cur.alt[0].type === 'If') { w.flushComments(ind + 1, lineOf(cur.alt[0])); cur = cur.alt[0]; continue; }
                if (cur.alt && cur.alt.length) {
                    w.out(ind, L === 'python' ? 'else:' : L === 'vba' ? 'Else' : '} else {');
                    writeBlock(w, cur.alt, ind + 1, ctx);
                }
                break;
            }
            if (L === 'vba') w.out(ind, 'End If');
            else if (C) w.out(ind, '}');
            return;
        }
        case 'ForRange': {
            var from = s.from, to = s.to, step = s.step;
            // range(a, b + 1) is "a to b"
            if (!s.inclusive && !step && to.type === 'Binary' && to.op === '+' && to.right.type === 'Lit' && to.right.value === 1 && L !== 'python') {
                s = { type: 'ForRange', name: s.name, from: from, to: to.left, step: null, inclusive: true, body: s.body, loc: s.loc };
                to = s.to;
            }
            var neg = step && step.type === 'Lit' && step.value < 0;
            var stepStr = step ? E(w, step, 0) : null;
            if (L === 'python') {
                var end = s.inclusive ? addConst(to, neg ? -1 : 1) : to;
                var rng = (from.type === 'Lit' && from.value === 0 && !step) ? E(w, end, 0) : E(w, from, 0) + ', ' + E(w, end, 0) + (step ? ', ' + stepStr : '');
                w.out(ind, 'for ' + s.name + ' in range(' + rng + '):');
            } else if (L === 'vba') {
                var last = s.inclusive ? to : addConst(to, neg ? 1 : -1);
                w.out(ind, 'For ' + s.name + ' = ' + E(w, from, 0) + ' To ' + E(w, last, 0) + (step ? ' Step ' + stepStr : ''));
            } else {
                var cmp = neg ? (s.inclusive ? ' >= ' : ' > ') : (s.inclusive ? ' <= ' : ' < ');
                var inc = !step ? s.name + '++' : (neg && step.value === -1 ? s.name + '--' : s.name + ' += ' + stepStr);
                var decl = L === 'javascript' ? 'var ' : 'int ';
                w.out(ind, 'for (' + decl + s.name + ' = ' + E(w, from, 0) + '; ' + s.name + cmp + E(w, to, 7) + '; ' + inc + ') {');
            }
            var hadName = ctx.declared[s.name];
            ctx.declared[s.name] = true;
            ctx.loops.push('For');
            writeBlock(w, s.body, ind + 1, ctx);
            ctx.loops.pop();
            if (!hadName && L !== 'python' && L !== 'vba') delete ctx.declared[s.name];
            if (L === 'vba') w.out(ind, 'Next ' + s.name);
            else if (C) w.out(ind, '}');
            return;
        }
        case 'ForEach': {
            var it = E(w, s.iter, 0);
            if (L === 'python') w.out(ind, 'for ' + s.name + ' in ' + it + ':');
            else if (L === 'vba') {
                if (!ctx.declared[s.name] && !ctx.params[s.name]) { w.out(ind, 'Dim ' + s.name); }
                w.out(ind, 'For Each ' + s.name + ' In ' + it);
            } else if (L === 'csharp') w.out(ind, 'foreach (var ' + s.name + ' in ' + it + ') {');
            else if (L === 'java') w.out(ind, 'for (var ' + s.name + ' : ' + it + ') {');
            else if (L === 'cpp') w.out(ind, 'for (auto ' + s.name + ' : ' + it + ') {');
            else {
                // ES5 (Qt 5.7+): an index loop
                var listName = s.iter.type === 'Id' ? it : freeName(w, ctx, s.name + 'List');
                var idx = freeName(w, ctx, ['i', 'j', 'k', 'n', 'idx']);
                if (s.iter.type !== 'Id') w.out(ind, 'var ' + listName + ' = ' + it + ';');
                w.out(ind, 'for (var ' + idx + ' = 0; ' + idx + ' < ' + listName + '.length; ' + idx + '++) {');
                w.out(ind + 1, 'var ' + s.name + ' = ' + listName + '[' + idx + '];');
            }
            var had = ctx.declared[s.name];
            ctx.declared[s.name] = true;
            ctx.loops.push('For');
            writeBlock(w, s.body, ind + 1, ctx);
            ctx.loops.pop();
            if (!had && C) delete ctx.declared[s.name];
            if (L === 'vba') w.out(ind, 'Next ' + s.name);
            else if (C) w.out(ind, '}');
            return;
        }
        case 'While': {
            var c2 = E(w, s.test, 0);
            if (L === 'python') w.out(ind, 'while ' + c2 + ':');
            else if (L === 'vba') w.out(ind, 'Do While ' + c2);
            else w.out(ind, 'while (' + c2 + ') {');
            ctx.loops.push('Do');
            writeBlock(w, s.body, ind + 1, ctx);
            ctx.loops.pop();
            if (L === 'vba') w.out(ind, 'Loop');
            else if (C) w.out(ind, '}');
            return;
        }
        case 'DoWhile': {
            ctx.loops.push('Do');
            if (L === 'python') {
                w.out(ind, 'while True:');
                writeBlock(w, s.body, ind + 1, ctx);
                w.out(ind + 1, 'if not (' + E(w, s.test, 0) + '):');
                w.out(ind + 2, 'break');
            } else if (L === 'vba') {
                w.out(ind, 'Do');
                writeBlock(w, s.body, ind + 1, ctx);
                w.out(ind, 'Loop While ' + E(w, s.test, 0));
            } else {
                w.out(ind, 'do {');
                writeBlock(w, s.body, ind + 1, ctx);
                w.out(ind, '} while (' + E(w, s.test, 0) + ');');
            }
            ctx.loops.pop();
            return;
        }
        case 'Break':
            if (L === 'vba') { w.out(ind, 'Exit ' + (ctx.loops[ctx.loops.length - 1] || 'For')); return; }
            simpleStmt(w, s, ind, 'break', ctx);
            return;
        case 'Continue':
            if (L === 'vba') throw new ConvertError('VBA has no "continue"');
            simpleStmt(w, s, ind, 'continue', ctx);
            return;
        case 'Return': {
            if (L === 'vba') {
                if (s.value) w.out(ind, (isObjectish(s.value) ? 'Set ' : '') + ctx.fn + ' = ' + E(w, s.value, 0));
                if (!(isLast && ctx.depth === 1)) w.out(ind, ctx.isFunction ? 'Exit Function' : 'Exit Sub');
                return;
            }
            simpleStmt(w, s, ind, 'return' + (s.value ? ' ' + E(w, s.value, 0) : ''), ctx);
            return;
        }
        case 'Throw': {
            var v = E(w, s.value, 0);
            var t2 = L === 'python' ? 'raise Exception(' + v + ')' : L === 'vba' ? 'Err.Raise 1000, , ' + v : L === 'csharp' ? 'throw new Exception(' + v + ')' :
                L === 'java' ? 'throw new RuntimeException(' + v + ')' : L === 'cpp' ? 'throw runtime_error(' + v + ')' : 'throw new Error(' + v + ')';
            simpleStmt(w, s, ind, t2, ctx);
            return;
        }
        case 'Try': {
            if (L === 'vba') {
                w.warn('VBA has no Try/Catch: the error handling of this block was left out', lineOf(s));
                w.out(ind, w.commentPrefix() + 'TODO: this block had error handling (try/catch); VBA has no Try.');
                writeBody(w, s.body, ind, ctx);
                if (s.finalizer) writeBody(w, s.finalizer, ind, ctx);
                return;
            }
            var p = s.param || 'e';
            if (L === 'python') w.out(ind, 'try:');
            else w.out(ind, 'try {');
            writeBlock(w, s.body, ind + 1, ctx);
            if (s.handler) {
                if (L === 'python') w.out(ind, 'except Exception as ' + p + ':');
                else if (L === 'csharp') w.out(ind, '} catch (Exception ' + p + ') {');
                else if (L === 'java') w.out(ind, '} catch (Exception ' + p + ') {');
                else if (L === 'cpp') w.out(ind, '} catch (exception& ' + p + ') {');
                else w.out(ind, '} catch (' + p + ') {');
                writeBlock(w, s.handler, ind + 1, ctx);
            }
            if (s.finalizer) {
                if (L === 'python') w.out(ind, 'finally:');
                else w.out(ind, '} finally {');
                writeBlock(w, s.finalizer, ind + 1, ctx);
            }
            if (C) w.out(ind, '}');
            return;
        }
        case 'Switch': {
            var d = E(w, s.disc, 0);
            if (L === 'python') {
                var firstCase = true, deflt = null;
                s.cases.forEach(function (cs) {
                    var tests = cs.tests.filter(function (x) { return x; });
                    if (tests.length < cs.tests.length) { deflt = cs; if (!tests.length) return; }
                    var conds = tests.map(function (x) { return d + ' == ' + E(w, x, 7); }).join(' or ');
                    w.out(ind, (firstCase ? 'if ' : 'elif ') + conds + ':');
                    writeBlock(w, cs.body, ind + 1, ctx);
                    firstCase = false;
                });
                if (deflt) {
                    if (firstCase) { writeBody(w, deflt.body, ind, ctx); return; }
                    w.out(ind, 'else:');
                    writeBlock(w, deflt.body, ind + 1, ctx);
                }
                return;
            }
            if (L === 'vba') {
                w.out(ind, 'Select Case ' + d);
                s.cases.forEach(function (cs) {
                    var tests = cs.tests.filter(function (x) { return x; });
                    w.out(ind + 1, tests.length < cs.tests.length && !tests.length ? 'Case Else' : 'Case ' + tests.map(function (x) { return E(w, x, 0); }).join(', '));
                    writeBlock(w, cs.body, ind + 2, ctx);
                });
                w.out(ind, 'End Select');
                return;
            }
            w.out(ind, 'switch (' + d + ') {');
            s.cases.forEach(function (cs) {
                cs.tests.forEach(function (x) { w.out(ind + 1, x ? 'case ' + E(w, x, 0) + ':' : 'default:'); });
                ctx.loops.push('Select');
                writeBlock(w, cs.body, ind + 2, ctx, true);
                ctx.loops.pop();
                var lastS = cs.body[cs.body.length - 1];
                if (!lastS || (lastS.type !== 'Return' && lastS.type !== 'Throw')) w.out(ind + 2, 'break;');
            });
            w.out(ind, '}');
            return;
        }
        case 'Function': throw new ConvertError('nested functions');
        }
        throw new ConvertError(s.type);
    }

    function joinWithSpaces(args) {
        var out = [];
        args.forEach(function (a, i) { if (i) out.push({ type: 'Lit', value: ' ' }); out.push(a); });
        return out;
    }
    function addConst(n, k) {
        if (n.type === 'Lit' && typeof n.value === 'number') return { type: 'Lit', value: n.value + k };
        if (n.type === 'Binary' && (n.op === '-' || n.op === '+') && n.right.type === 'Lit' && typeof n.right.value === 'number') {
            var v = (n.op === '+' ? n.right.value : -n.right.value) + k;
            if (v === 0) return n.left;
            return { type: 'Binary', op: v > 0 ? '+' : '-', left: n.left, right: { type: 'Lit', value: Math.abs(v) } };
        }
        return { type: 'Binary', op: k > 0 ? '+' : '-', left: n, right: { type: 'Lit', value: Math.abs(k) } };
    }
    function isObjectish(v) {
        if (!v) return false;
        if (v.type === 'Object' || v.type === 'Array') return false;
        if (v.type === 'Call') {
            var n = v.callee.type === 'Id' ? v.callee.name : v.callee.type === 'Member' ? v.callee.name : '';
            return /^(Worksheets|Sheets|Range|Cells|CreateObject|Offset|Resize|End|createWidget|widget)$/.test(n);
        }
        if (v.type === 'Member') return /^(ActiveSheet|ThisWorkbook|UsedRange|ActiveCell)$/.test(v.name);
        return v.type === 'Id' && /^(ActiveSheet|ThisWorkbook)$/.test(v.name);
    }

    // a variable name not used anywhere in the current function
    function freeName(w, ctx, candidates) {
        if (typeof candidates === 'string') candidates = [candidates];
        for (var k = 0; ; k++) {
            for (var i = 0; i < candidates.length; i++) {
                var n = candidates[i] + (k ? String(k + 1) : '');
                if (!has(w.usedNames || {}, n) && !has(ctx.declared, n)) { ctx.declared[n] = true; return n; }
            }
        }
    }
    function collectNames(node, out) {
        if (!node || typeof node !== 'object') return out;
        if (node.length !== undefined && typeof node !== 'string') { for (var i = 0; i < node.length; i++) collectNames(node[i], out); return out; }
        if (node.type === 'Id') out[node.name] = true;
        if (node.name && typeof node.name === 'string' && (node.type === 'Var' || node.type === 'ForRange' || node.type === 'ForEach')) out[node.name] = true;
        for (var k in node) if (has(node, k) && k !== 'loc' && typeof node[k] === 'object') collectNames(node[k], out);
        return out;
    }

    function writeBlock(w, list, ind, ctx) {
        var before = w.lines.length;
        ctx.depth++;
        writeBody(w, list, ind, ctx);
        ctx.depth--;
        if (w.lang === 'python' && w.lines.length === before) w.out(ind, 'pass');
        else if (w.lang === 'python') {
            // only comments were written: Python still needs a statement
            var onlyComments = true;
            for (var i = before; i < w.lines.length; i++) if (!/^\s*#/.test(w.lines[i])) onlyComments = false;
            if (onlyComments) w.out(ind, 'pass');
        }
    }

    // ---- functions and module
    function hasValueReturn(list) {
        var found = false;
        (function walk(arr) {
            for (var i = 0; i < arr.length && !found; i++) {
                var s = arr[i];
                if (!s) continue;
                if (s.type === 'Return' && s.value) { found = true; return; }
                ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
            }
        })(list);
        return found;
    }

    function paramList(w, f) {
        var L = w.lang;
        return f.params.map(function (p) {
            if (L === 'csharp') return 'dynamic ' + p;
            if (L === 'java') return 'Object ' + p;
            if (L === 'cpp') return 'QVariant ' + p;
            return p;
        }).join(', ');
    }

    function writeFunction(w, f, ind, globals) {
        var L = w.lang;
        var ctx = { declared: {}, params: {}, pending: {}, loops: [], fn: f.name, isFunction: hasValueReturn(f.body), depth: 0, globals: globals, sourceLines: w.sourceLines };
        w.locals = ctx.declared;
        w.usedNames = collectNames(f.body, {});
        f.params.forEach(function (p) { ctx.params[p] = true; ctx.declared[p] = true; });
        var startLine = lineOf(f);
        w.flushComments(ind, startLine);
        var ret = ctx.isFunction;
        if (L === 'python') w.out(ind, 'def ' + f.name + '(' + f.params.map(function (p) { return p + '=None'; }).join(', ') + '):');
        else if (L === 'vba') w.out(ind, (ret ? 'Function ' : 'Sub ') + f.name + '(' + f.params.join(', ') + ')');
        else if (L === 'csharp') w.out(ind, 'public ' + (ret ? 'dynamic ' : 'void ') + f.name + '(' + paramList(w, f) + ')');
        else if (L === 'java') w.out(ind, 'public static ' + (ret ? 'Object ' : 'void ') + f.name + '(' + paramList(w, f) + ') {');
        else if (L === 'cpp') w.out(ind, (ret ? 'QVariant ' : 'void ') + f.name + '(' + paramList(w, f) + ') {');
        else w.out(ind, 'function ' + f.name + '(' + f.params.join(', ') + ') {');
        if (L === 'csharp') w.out(ind, '{');
        writeBlock(w, f.body, ind + 1, ctx);
        // comments inside the function body after its last statement
        if (f.loc && f.loc.end) w.flushComments(ind + 1, f.loc.end.line);
        if (L === 'vba') w.out(ind, ret ? 'End Function' : 'End Sub');
        else if (L !== 'python') w.out(ind, '}');
    }

    function writeModule(lang, items, comments, opts, sourceLines, moduleName) {
        var w = new Writer(lang, opts);
        w.comments = comments.slice().sort(function (a, b) { return a.line - b.line; });
        w.sourceLines = sourceLines;
        var L = lang;
        var cls = (moduleName || 'Module').replace(/[^A-Za-z0-9_]/g, '');
        if (!/^[A-Za-z_]/.test(cls)) cls = 'M' + cls;
        if (!/Module$/.test(cls)) cls += 'Module';
        var ind = 0;
        // leading comments (module header) stay on top
        var firstLine = items.length ? lineOf(items[0]) : undefined;
        w.flushComments(0, firstLine);
        if (L === 'csharp') { w.out(0, 'using System;'); w.out(0, 'using System.Collections.Generic;'); w.out(0, ''); w.out(0, 'public class ' + cls); w.out(0, '{'); ind = 1; }
        if (L === 'java') { w.out(0, 'import java.util.*;'); w.out(0, ''); w.out(0, 'public class ' + cls + ' {'); ind = 1; }
        if (L === 'cpp') { w.out(0, '#include <iostream>'); w.out(0, '#include <string>'); w.out(0, '#include <vector>'); w.out(0, 'using namespace std;'); w.out(0, ''); }
        var headerLen = w.lines.length;
        var globals = {};
        items.forEach(function (s) { if (s.type === 'Var') globals[s.name] = true; });
        var moduleCtx = { declared: {}, params: {}, pending: {}, loops: [], fn: '', depth: 0, globals: {}, sourceLines: sourceLines };
        var prevWasFn = false;
        for (var i = 0; i < items.length; i++) {
            var s = items[i];
            if (s.type === 'Function') {
                if (w.lines.length > headerLen && w.lines[w.lines.length - 1] !== '') w.out(0, '');
                writeFunction(w, s, ind, globals);
                prevWasFn = true;
            } else {
                if (prevWasFn) w.out(0, '');
                prevWasFn = false;
                if ((L === 'vba' || L === 'csharp' || L === 'java') && s.type !== 'Var' && s.type !== 'Unsupported') {
                    w.flushComments(ind, lineOf(s));
                    var reason = L === 'vba' ? 'VBA runs code only inside a Sub' : 'code outside a method';
                    w.todo(ind, sourceLines.slice(lineOf(s) - 1, s.loc && s.loc.end ? s.loc.end.line : lineOf(s)).join('\n'), reason, lineOf(s));
                    continue;
                }
                if (s.type === 'Var' && (L === 'csharp' || L === 'java')) {
                    w.flushComments(ind, lineOf(s));
                    var v = s.init ? ' = ' + E(w, s.init, 0) : (L === 'csharp' ? ' = null' : ' = null');
                    w.out(ind, (L === 'csharp' ? 'static dynamic ' : 'static Object ') + s.name + v + ';');
                    continue;
                }
                if (s.type === 'Var' && L === 'vba') {
                    w.flushComments(ind, lineOf(s));
                    w.out(ind, 'Public ' + s.name);
                    if (s.init) w.todo(ind, s.name + ' = ' + E(w, s.init, 0), 'module variables start empty in VBA; set it in a Sub', lineOf(s));
                    continue;
                }
                writeStmt(w, s, ind, moduleCtx, false);
            }
        }
        w.flushComments(ind);
        if (L === 'csharp' || L === 'java') w.out(0, '}');
        if (L === 'python' && w.usesMath) w.lines.unshift('import math');
        var text = w.lines.join('\n').replace(/\n{3,}/g, '\n\n').replace(/^\n+/, '') + '\n';
        return { code: text, warnings: w.warnings };
    }

    // Comments on the same line as code stay trailing comments.
    function markTrailing(comments, sourceLines) {
        comments.forEach(function (c) {
            var line = sourceLines[c.line - 1] || '';
            var t = String(c.text);
            var idx = line.indexOf(t);
            var before = idx > 0 ? line.substring(0, idx) : '';
            before = before.replace(/(\/\/|\/\*|#|')\s*$/, '');
            c.sameLineAsCode = /\S/.test(before) || !!c.trailing;
        });
    }

    // Public entry: code (already translated to JavaScript for VBA/C#/Java/C++ when js is given),
    // source language, target language, original source (for TODO comments), known names.
    function convert(args) {
        var from = args.from, to = args.to, known = {};
        (args.known || []).forEach(function (n) { known[n] = true; });
        var pyFunctions = {};
        ['print', 'len', 'str', 'int', 'float', 'range', 'abs', 'min', 'max', 'round', 'sorted', 'sum', 'list', 'dict', 'js',
         'Worksheets', 'Sheets', 'MsgBox', 'xlUp', 'xlDown', 'xlToLeft', 'xlToRight', 'vbCrLf', 'vbNewLine', 'vbLf', 'vbCr', 'vbTab',
         'vbOKOnly', 'vbOKCancel', 'vbYesNo', 'vbYesNoCancel', 'vbInformation', 'vbExclamation', 'vbCritical', 'vbQuestion', 'vbYes', 'vbNo', 'vbOK', 'vbCancel'].forEach(function (n) { pyFunctions[n] = true; });
        var jsGlobals = {};
        (args.jsGlobals || []).forEach(function (n) { jsGlobals[n] = true; });
        var parsed, sourceLines = String(args.source).replace(/\r\n?/g, '\n').split('\n');
        if (from === 'python') {
            var pp = new PyParser(args.source, args.known);
            parsed = pp.program();
        } else {
            parsed = parseJs(args.js !== undefined && args.js !== null && args.js !== '' ? args.js : args.source);
        }
        var jsLines = from === 'python' ? sourceLines : String(args.js || args.source).replace(/\r\n?/g, '\n').split('\n');
        markTrailing(parsed.comments, jsLines);
        var raiser = new Raiser(args.js || args.source, known);
        raiser.lines = sourceLines;
        if (from === 'python') raiser.source = { python: true, substring: function () { return ''; } };
        var items = [];
        for (var i = 0; i < parsed.body.length; i++) {
            var s = parsed.body[i];
            var r;
            try { r = raiser.stmt(s); } catch (e) {
                if (!(e instanceof ConvertError)) throw e;
                var ln = s.loc ? s.loc.start.line : 1, le = s.loc ? s.loc.end.line : ln;
                r = { type: 'Unsupported', text: sourceLines.slice(ln - 1, le).join('\n'), reason: e.message, loc: s.loc };
            }
            if (!r) continue;
            if (r.type === 'Many') Array.prototype.push.apply(items, r.list); else items.push(r);
        }
        // statements inside functions that failed to raise were caught per statement below
        var out = writeModule(to, items, parsed.comments, { known: known, pyFunctions: pyFunctions, jsGlobals: jsGlobals }, sourceLines, args.module);
        return out;
    }

    // Statement-level safety: a statement that cannot be raised becomes Unsupported instead of
    // failing the whole function.
    var origList = Raiser.prototype.list;
    Raiser.prototype.list = function (arr) {
        var out = [];
        for (var i = 0; i < arr.length; i++) {
            var r;
            try { r = this.stmt(arr[i]); } catch (e) {
                if (!(e instanceof ConvertError)) throw e;
                var s = arr[i];
                var ln = s.loc ? s.loc.start.line : 0, le = s.loc ? s.loc.end.line : ln;
                r = { type: 'Unsupported', text: this.lines ? this.lines.slice(ln - 1, le).join('\n') : '', reason: e.message, loc: s.loc, needsText: true };
            }
            if (r === null) continue;
            if (r.type === 'Many') Array.prototype.push.apply(out, r.list);
            else out.push(r);
        }
        return out;
    };
    void origList;

    return {
        convert: function (args) {
            try {
                var r = convert(args);
                return { ok: true, code: r.code, warnings: r.warnings };
            } catch (e) {
                return { ok: false, error: (e && e.message) ? e.message : String(e) };
            }
        },
        ConvertError: ConvertError
    };
})();
