// Code converter: translates a script module between the seven languages of the builder
// (JavaScript, Python, VBA, C#, Java, C++, R).
//
// Front ends: JavaScript is parsed with acorn. VBA, C#, Java, C++ and R are first translated to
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

    // ------------------------------------------------------------------ R: vectors and data frames
    // R calculates with whole vectors: "amount > 100" is one answer per element and sales$Amount is a
    // column. Those stay calls of the R functions (RLang.gt(amount, 100)) when the code is converted;
    // single values become plain operators. This finds out which variables hold what:
    // 'vec' (a vector), 'df' (a table), 'list', 'one' (a single value) or null (not known).
    var R_EACH = /^(add|minus|mul|div|mod|idiv|pow|neg|pos|not|eq|ne|lt|gt|le|ge|and|or|isin|round|signif|abs|sqrt|exp|log|log2|log10|sin|cos|tan|floor|ceiling|trunc|paste|paste0|toupper|tolower|trimws|nchar|substr|substring|gsub|sub|grepl|regexpr|sprintf|format|formatC|prettyNum|as_numeric|as_double|as_integer|as_character|as_logical|as_Date|is_na|is_nan|is_finite|ifelse|pmin|pmax|startsWith|endsWith|months|weekdays|strrep|chartr|call)$/;
    var R_VECTOR = /^(seq|seq_len|seq_along|colon|rep|rep_len|sort|order|unique|which|cumsum|cumprod|cummax|cummin|diff|sapply|vapply|mapply|unlist|names|colnames|quantile|tapply|table|range|numeric|character|logical|integer|vector|setdiff|union|intersect|rnorm|runif|rbinom|rpois|sample|append|append1|combine|colSums|colMeans|rowSums|rowMeans|fivenum|duplicated|rank|summary|rownames|levels|cut|scale|factor|as_vector|setNames)$/;
    var R_TABLE = /^(as_data_frame|data_frame|aggregate|merge|rbind|cbind|expand_grid|na_omit|stack|transform)$/;
    var R_SAME = /^(head|tail|rev|subset|v|test|n|items|invisible|identity|setm|setn|setn1|setk|setk1|setel|seti|set2|setcell|push|Filter|names_set)$/;
    var R_ALL = /^(mean|median|sd|var|sum|max|min|prod|quantile|cor|cumsum|sort|order|seq_along|unique|rev|which|IQR|range|diff|table|tapply)$/;
    function rFunctionOf(n) {
        var m = n && n.type === 'CallExpression' ? /^(?:__R|RLang)\.(\w+)$/.exec(calleeName(n.callee) || '') : null;
        return m ? m[1] : '';
    }
    function rArgs(f, n) { return f === 'call' && n.arguments[1] && n.arguments[1].type === 'ArrayExpression' ? n.arguments[1].elements : n.arguments; }
    function joinShapes(a, b) { return a === b || !b ? a : !a ? b : a === 'date' || b === 'date' ? 'date' : a === 'df' || b === 'df' ? 'df' : a === 'vec' || b === 'vec' ? 'vec' : a === 'list' || b === 'list' ? 'list' : 'one'; }
    function RShapes(program) {
        var self = this;
        this.module = {};
        this.scopes = {};
        this.returns = {};
        this.grows = {};
        this.columns = {};          // table -> the names of its columns that the code mentions
        this.functions = {};
        this.scope = this.module;
        program.body.forEach(function (s) { if (s.type === 'FunctionDeclaration') { self.functions[s.id.name] = s; self.scopes[s.id.name] = {}; } });
        for (var round = 0; round < 5; round++) program.body.forEach(function (s) {
            self.scope = s.type === 'FunctionDeclaration' ? self.scopes[s.id.name] : self.module;
            self.look(s.type === 'FunctionDeclaration' ? s.body : s, s.type === 'FunctionDeclaration' ? s : null);
        });
        this.scope = this.module;
    }
    RShapes.prototype = {
        note: function (name, shape) {
            var where = has(this.scope, name) || this.scope === this.module || !has(this.module, name) ? this.scope : this.module;
            where[name] = joinShapes(where[name], shape);
        },
        look: function (n, fn) {
            var self = this;
            if (!n || typeof n !== 'object') return;
            if (Array.isArray(n)) { n.forEach(function (x) { self.look(x, fn); }); return; }
            if (n.type === 'VariableDeclarator' && n.init) this.note(n.id.name, this.of(n.init));
            if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier') this.note(n.left.name, this.of(n.right));
            if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier') this.noteColumns(n.left.name, n.right);
            if (n.type === 'VariableDeclarator' && n.init) this.noteColumns(n.id.name, n.init);
            if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier' && /^(setn1?|push|append1)$/.test(rFunctionOf(n.right))) this.grows[n.left.name] = true;
            if (n.type === 'ReturnStatement' && fn && n.argument) this.returns[fn.id.name] = joinShapes(this.returns[fn.id.name], this.of(n.argument));
            if (n.type === 'CallExpression') {
                if (n.callee.type === 'Identifier' && has(this.functions, n.callee.name)) {
                    var called = n.callee.name;
                    this.functions[called].params.forEach(function (p, i) { if (n.arguments[i]) self.scopes[called][p.name] = joinShapes(self.scopes[called][p.name], self.of(n.arguments[i])); });
                }
                // mean(y): y is a vector
                if (fn && R_ALL.test(rFunctionOf(n)) && n.arguments.length === 1 && n.arguments[0].type === 'Identifier' &&
                    fn.params.some(function (p) { return p.name === n.arguments[0].name; })) this.note(n.arguments[0].name, 'vec');
            }
            for (var k in n) if (k !== 'loc' && k !== 'type' && has(n, k) && n[k] && typeof n[k] === 'object') this.look(n[k], fn);
        },
        noteColumns: function (name, n) {
            var cols = this.columns[name] = this.columns[name] || {}, self = this;
            (function walk(x) {
                if (!x || typeof x !== 'object') return;
                if (Array.isArray(x)) { x.forEach(walk); return; }
                if (x.type === 'Identifier' && has(self.columns, x.name) && x.name !== name) Object.keys(self.columns[x.name]).forEach(function (c) { cols[c] = true; });
                if (x.type === 'Literal' && typeof x.value === 'string') {
                    if (/^\s*select\s/i.test(x.value)) (x.value.replace(/\sfrom\s[\s\S]*/i, '').match(/[A-Za-z_]\w*/g) || []).forEach(function (c) { cols[c] = true; });
                    else cols[x.value] = true;
                }
                for (var k in x) if (k !== 'loc' && k !== 'type') walk(x[k]);
            })(n);
        },
        many: function (n) { var s = this.of(n); return s === 'vec' || s === 'df'; },
        anyMany: function (list) { for (var i = 0; i < list.length; i++) if (this.many(list[i])) return true; return false; },
        of: function (n) {
            if (!n) return null;
            switch (n.type) {
            case 'Literal': return 'one';
            case 'ObjectExpression': return 'map';
            case 'NewExpression': return 'map';
            case 'Identifier': return this.scope[n.name] || this.module[n.name] || null;
            case 'ConditionalExpression': return joinShapes(this.of(n.consequent), this.of(n.alternate));
            case 'ArrayExpression': return n.elements.length > 1 && n.elements.every(function (e) { return e.type === 'Literal'; }) ? 'vec' : null;
            case 'CallExpression': {
                var name = calleeName(n.callee) || '', f = rFunctionOf(n);
                if (name === '__mapOf' || name === 'mapOf' || name === '__R.new_env') return 'map';
                if (/^(db\.(query|rows)|excel\.readObjects)$/.test(name)) return 'df';
                if (has(this.functions, name)) return this.returns[name] || null;
                if (!f) return null;
                var a = rArgs(f, n);
                if (f === 'call' && n.arguments[0].type === 'Literal') {
                    f = String(n.arguments[0].value).replace(/\./g, '_');
                    if (/^paste0?$/.test(f) && n.arguments[2] && n.arguments[2].elements.some(function (e) { return e.value === 'collapse'; })) return 'one';
                }
                if (f === 'as_Date' || f === 'Sys_Date' || f === 'Sys_time' || f === 'as_POSIXct') return this.anyMany(a) ? 'vec' : 'date';
                if ((f === 'add' || f === 'minus') && this.of(a[0]) === 'date') return 'date';
                if (f === 'c') return a.length > 1 || this.anyMany(a) ? 'vec' : null;
                if (f === 'get') return this.of(a[0]) === 'df' ? 'vec' : null;
                if (f === 'key' || f === 'el') return this.of(a[0]) === 'df' && a[1].type === 'Literal' && typeof a[1].value === 'string' ? 'vec' : this.of(a[0]) === 'vec' ? 'one' : null;
                if (f === 'at' || f === 'at1') return rFunctionOf(a[0]) === 'strsplit' || rFunctionOf(a[0]) === 'regmatches' ? 'vec' : this.of(a[0]) === 'vec' ? 'one' : null;
                if (f === 'cell') return 'one';
                if (f === 'sub1') {
                    if (this.of(a[0]) === 'df') return 'df';
                    if (this.of(a[0]) === 'list') return 'list';
                    var i = a[1];
                    return i && (this.many(i) || (i.type === 'Literal' && typeof i.value !== 'number' && typeof i.value !== 'string') || (i.type === 'UnaryExpression' && i.operator === '-') || rFunctionOf(i) === 'neg') ? 'vec' : 'one';
                }
                if (f === 'sub2') return a[2] && a[2].type === 'Literal' && typeof a[2].value === 'string' ? (a[1].type === 'Identifier' && !this.many(a[1]) && a[1].name !== 'undefined' ? 'one' : 'vec') : 'df';
                if (f === 'list' || f === 'lapply' || f === 'strsplit' || f === 'split' || f === 'Map' || f === 'as_list') return 'list';
                if (f === 'do_call') return a[0] && /\.(rbind|cbind)$/.test(calleeName(a[0]) || '') ? 'df' : null;
                if (R_TABLE.test(f)) return 'df';
                if (R_SAME.test(f)) return this.of(f === 'Filter' ? a[1] : a[0]);
                if (R_EACH.test(f)) return this.anyMany(a) ? 'vec' : 'one';
                if (f === 'summary') return this.of(a[0]) === 'df' ? 'list' : 'vec';
                if (f === 'Reduce') return a.length > 3 || (n.arguments[2] && n.arguments[2].elements && n.arguments[2].elements.some(function (e) { return e.value === 'accumulate'; })) ? 'vec' : null;
                if (R_VECTOR.test(f)) return 'vec';
                return 'one';
            }
            }
            return null;
        }
    };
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
                if (out.length && out[out.length - 1].type === 'Return' && st && st.type === 'Return') continue;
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
        // sapply(x, function(v) ...) in the middle of an expression: the loop goes before the statement
        hoisted: function (s) {
            var self = this, slot = { VariableDeclaration: 'declarations', ExpressionStatement: 'expression', ReturnStatement: 'argument', IfStatement: 'test' }[s.type], before = [];
            if (!slot || !s[slot]) return null;
            var walk = function (n, direct) {
                if (!n || typeof n !== 'object') return n;
                if (Array.isArray(n)) return n.map(function (x) { return walk(x, false); });
                if (n.type === 'FunctionExpression' || n.type === 'ConditionalExpression' || n.type === 'LogicalExpression') return n;
                if (n.type === 'VariableDeclarator') { var d = shallow(n); d.init = walk(n.init, true); return d; }
                if (n.type === 'AssignmentExpression' && n.left.type === 'Identifier') { var as = shallow(n); as.right = walk(n.right, true); return as; }
                var c = shallow(n);
                for (var k in c) if (k !== 'loc' && k !== 'type' && c[k] && typeof c[k] === 'object') c[k] = walk(c[k], false);
                if (direct || c.type !== 'CallExpression' || !/^(sapply|lapply|Filter)$/.test(rFunctionOf(c))) return c;
                var name = self.freshName('items'), loop = self.mapped(c, name, s.loc);
                if (!loop) return c;
                self.shapes.note(name, rFunctionOf(c) === 'lapply' ? 'list' : 'vec');
                before = before.concat([{ type: 'Var', name: name, init: { type: 'Array', items: [] }, loc: s.loc }], loop);
                return { type: 'Identifier', name: name };
            };
            var changed = shallow(s);
            changed[slot] = walk(s[slot], s.type === 'ReturnStatement');
            return before.length ? { before: before, stmt: changed } : null;
        },
        freshName: function (base) {
            for (var i = 1; ; i++) {
                var name = i === 1 ? base : base + i;
                if (!has(this.usedNames, name)) { this.usedNames[name] = true; return name; }
            }
        },
        // function(v) ... as a value becomes a function of the module, when it uses no variable of the function around it
        lifted: function (e) {
            if (!this.shapes) throw new ConvertError('function expressions');
            var own = {}, outer = this.inFunction ? this.shapes.scope : {}, clash = false, params = this.inFunction ? this.inFunction.params : [];
            e.params.forEach(function (p) { own[p.name] = true; });
            (function names(n) {
                if (!n || typeof n !== 'object') return;
                if (n.type === 'VariableDeclarator') own[n.id.name] = true;
                for (var k in n) if (k !== 'loc') names(n[k]);
            })(e.body);
            (function uses(n) {
                if (!n || typeof n !== 'object') return;
                if (n.type === 'Identifier' && !has(own, n.name) && (has(outer, n.name) || params.some(function (p) { return p.name === n.name; }))) clash = true;
                for (var k in n) if (k !== 'loc' && !(k === 'property' && !n.computed)) uses(n[k]);
            })(e.body);
            if (clash) throw new ConvertError('a function that uses the variables around it');
            var name = this.freshName('each'), scope = this.shapes.scope, inside = this.inFunction;
            this.shapes.scope = {};
            this.inFunction = e;
            try {
                this.extra.push({ type: 'Function', name: name, params: e.params.map(function (p) { return p.name; }), body: this.block(e.body), loc: e.loc });
            } finally { this.shapes.scope = scope; this.inFunction = inside; }
            return { type: 'Id', name: name };
        },
        stmt: function (s) {
            if (this.shapes) {
                var split = this.hoisted(s);
                if (split) { var rest = this.stmt(split.stmt); return { type: 'Many', list: split.before.concat(rest ? (rest.type === 'Many' ? rest.list : [rest]) : []) }; }
            }
            var self = this;
            switch (s.type) {
            case 'FunctionDeclaration':
                if (this.shapes) this.shapes.scope = this.shapes.scopes[s.id.name] || this.shapes.module;
                this.inFunction = s;
                try {
                    return { type: 'Function', name: s.id.name, params: s.params.map(function (p) { return p.type === 'AssignmentPattern' ? p.left.name : p.name; }),
                             body: foldResultVar(this.block(s.body), s.id.name), loc: s.loc };
                } finally {
                    this.inFunction = null;
                    if (this.shapes) this.shapes.scope = this.shapes.module;
                }
            case 'VariableDeclaration': {
                var mapped = s.declarations.length === 1 && s.declarations[0].init ? this.mapped(s.declarations[0].init, s.declarations[0].id.name, s.loc) : null;
                if (mapped) return { type: 'Many', list: [{ type: 'Var', name: s.declarations[0].id.name, init: { type: 'Array', items: [] }, loc: s.loc }].concat(mapped) };
                var list = [];
                for (var i = 0; i < s.declarations.length; i++) {
                    var d = s.declarations[i];
                    if (/^__/.test(d.id.name)) continue;
                    list.push({ type: 'Var', name: d.id.name, init: d.init ? this.expr(d.init) : null, loc: s.loc });
                    if (this.shapes && has(this.shapes.grows, d.id.name) && (!d.init || d.init.name === 'undefined' || isCall(d.init, 'RLang.c') || (d.init.type === 'Literal' && d.init.value === null))) {
                        if (!d.init || !d.init.arguments || !d.init.arguments.length) list[list.length - 1].init = { type: 'Array', items: [] };
                    }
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
                if (e.type === 'AssignmentExpression' && e.operator === '=') {
                    var loop = e.left.type === 'Identifier' ? this.mapped(e.right, e.left.name, s.loc) : null;
                    if (loop) return { type: 'Many', list: [{ type: 'Assign', op: '=', target: this.expr(e.left), value: { type: 'Array', items: [] }, loc: s.loc }].concat(loop) };
                    var change = this.rChange(e.left, e.right, s.loc);
                    if (change) return change;
                }
                if (isCall(e, 'Err.Raise') && e.arguments.length > 2) return { type: 'Throw', value: this.expr(e.arguments[2]), loc: s.loc };
                if (e.type === 'CallExpression' && /^(__R|RLang)\./.test(calleeName(e.callee) || '')) {
                    var rs = this.rStatement(calleeName(e.callee).replace(/^\w+\./, ''), e, s.loc);
                    if (rs !== undefined) return rs;
                }
                if (e.type === 'AssignmentExpression')
                    return { type: 'Assign', op: e.operator, target: this.expr(e.left), value: this.expr(e.right), loc: s.loc };
                if (e.type === 'UpdateExpression')
                    return { type: 'Assign', op: e.operator === '++' ? '+=' : '-=', target: this.expr(e.argument), value: { type: 'Lit', value: 1 }, loc: s.loc };
                var x = this.expr(e);
                if (x.type === 'Print' || x.type === 'Message') { x.loc = s.loc; return x; }
                return { type: 'Expr', expr: x, loc: s.loc };
            }
            case 'IfStatement': {
                // __R.isWarning(e): only R tells warnings from errors
                var warnTest = s.test.type === 'UnaryExpression' ? s.test.argument : s.test;
                if (isCall(warnTest, '__R.isWarning')) return s.test.type === 'UnaryExpression' ? null : { type: 'Many', list: this.block(s.alternate) };
                var guarded = this.guardedLoop(s);
                if (guarded) return guarded;
                return { type: 'If', test: this.expr(s.test), then: this.block(s.consequent),
                         alt: s.alternate ? (s.alternate.type === 'IfStatement' ? [this.stmt(s.alternate)] : this.block(s.alternate)) : null,
                         elseIf: !!(s.alternate && s.alternate.type === 'IfStatement'), loc: s.loc };
            }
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
            case 'ReturnStatement':
                if (s.argument) {
                    var made = this.mapped(s.argument, 'result', s.loc);
                    if (made) return { type: 'Many', list: [{ type: 'Var', name: 'result', init: { type: 'Array', items: [] }, loc: s.loc }].concat(made, [{ type: 'Return', value: { type: 'Id', name: 'result' }, loc: s.loc }]) };
                }
                return { type: 'Return', value: s.argument ? this.expr(s.argument) : null, loc: s.loc };
            case 'BreakStatement': return { type: 'Break', loc: s.loc };
            case 'ContinueStatement': return { type: 'Continue', loc: s.loc };
            case 'ThrowStatement': {
                var a = s.argument;
                if (a.type === 'NewExpression' && a.arguments.length) a = a.arguments[0];
                return { type: 'Throw', value: this.expr(a), loc: s.loc };
            }
            case 'TryStatement': {
                if (this.shapes) {
                    var uses = function (n, name) {
                        if (!n || typeof n !== 'object') return false;
                        if (isCall(n, name)) return true;
                        for (var k in n) if (k !== 'loc' && uses(n[k], name)) return true;
                        return false;
                    };
                    if (uses(s.handler, '__R.isWarning') && uses(s.block, 'RLang.warning')) throw new ConvertError('a warning that is caught');
                }
                var tryBody = this.block(s.block), param = s.handler && s.handler.param ? s.handler.param.name : 'e', outerErrors = this.errors, handler = null;
                this.errors = Object.create(outerErrors || null);
                this.errors[param] = true;
                var outerVba = this.vbaError;
                if (this.lang === 'vba') this.vbaError = param;
                try { if (s.handler) handler = this.block(s.handler.body); } finally { this.errors = outerErrors; this.vbaError = outerVba; }
                var fin = s.finalizer ? this.block(s.finalizer) : null;
                return { type: 'Try', body: tryBody, param: param === '__err' || param === '__e' ? 'e' : param, handler: handler, finalizer: fin && fin.length ? fin : null, loc: s.loc };
            }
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
        // R: the helpers of the translator become plain operators again
        rCall: function (f, plain, a, e) {
            var self = this, x = function (i) { return self.expr(a[i]); }, shapes = this.shapes;
            var many = function (i) { return !!shapes && !!a[i] && shapes.many(a[i]); };
            var kept = function () { return rFn(f, a.map(function (y) { return self.expr(y); })); };
            // subset(df, price > 10), with(df, sum(price)): the columns of the table are written out
            var lambda = function (n) { return n && n.type === 'FunctionExpression' && n.params.length === 1 && n.params[0].name === '__d' ? n.body.body[0].argument : null; };
            if (shapes && ((f === 'subset' && lambda(a[1])) || (f === 'with_' && lambda(a[1])) || (f === 'transform' && a[2] && a[2].elements && a[2].elements.every(lambda)))) {
                if (a[0].type !== 'Identifier') throw new ConvertError('column names without a table');
                var table = shapes.of(a[0]) === 'df' ? a[0] : null;
                if (!table) { shapes.note(a[0].name, 'df'); table = a[0]; }
                var filled = function (n) {
                    if (!n || typeof n !== 'object') return n;
                    if (Array.isArray(n)) return n.map(filled);
                    if (n.type === 'Identifier' && n.name === '__d') return table;
                    if (isCall(n, '__R.nse')) {
                        var other = n.arguments[2].body.body[0].argument;
                        return /^RLang\./.test(calleeName(other) || '') || (has(shapes.columns, table.name) && has(shapes.columns[table.name], n.arguments[1].value)) ? call(member(id('__R'), 'get'), [table, n.arguments[1]]) : filled(other);
                    }
                    var c = shallow(n);
                    for (var k in c) if (k !== 'loc' && c[k] && typeof c[k] === 'object') c[k] = filled(c[k]);
                    return c;
                };
                if (f === 'with_') return self.expr(filled(lambda(a[1])));
                if (f === 'subset') return rFn('sub2', [x(0), rFn('which', [self.expr(filled(lambda(a[1])))]), a[2] ? x(2) : { type: 'Lit', value: null }]);
                return a[1].elements.reduce(function (made, nm, i) { return rFn('setm', [made, self.expr(nm), self.expr(filled(lambda(a[2].elements[i])))]); }, x(0));
            }
            if (shapes) {
                var all = rArgs(f, e), fixed = f === 'test' || f === 'v' || f === 'n' || f === 'items';
                if ((has(R_OPS, f) || f === 'print' || f === 'as_numeric') && a.some(function (y) { return shapes.of(y) === 'date'; })) return kept();
                if (!fixed && f !== 'call' && R_EACH.test(f) && shapes.anyMany(all) && !(f === 'isin' && !many(0))) return kept();
                if ((f === 'get' || f === 'key' || f === 'el') && many(0)) {
                    if (shapes.of(a[0]) === 'df' || !(a[1].type === 'Literal' && typeof a[1].value === 'number')) return rFn(f === 'get' ? 'get' : 'el', [x(0), x(1)]);
                }
                if (f === 'mod' && a.some(function (y) { return (y.type === 'UnaryExpression' && y.operator === '-') || rFunctionOf(y) === 'neg' || (y.type === 'Literal' && y.value < 0); })) return kept();       // the sign of the divisor
                if (f === 'v' && shapes.of(a[0]) === 'vec') return kept();
                if ((f === 'names' || f === 'setm' || f === 'setk' || f === 'setk1' || f === 'max' || f === 'min') && many(0)) return kept();
                if (f === 'length' && /^(df|map)$/.test(shapes.of(a[0]) || '')) return kept();
                if (f === 'print' && /^(vec|df|list)$/.test(shapes.of(a[0]) || '')) return kept();
                if (f === 'cell' && many(0)) return rFn('sub2', [x(0), x(1), x(2)]);
                if (f === 'setcell') return rFn('set2', [x(0), x(1), x(2), x(3)]);
                if (f === 'formula' && a.length === 2 && a[0].type === 'ArrayExpression' && a[1].type === 'ArrayExpression' &&
                    a[0].elements.concat(a[1].elements).every(function (y) { return y.type === 'Literal' && typeof y.value === 'string'; })) return kept();
            }
            var lit = function (i) { return a[i] && a[i].type === 'Literal' ? a[i].value : undefined; };
            var math = function (m, args) { return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: m }, args: args }; };
            if (plain || f === 'isin') {
                if (has(R_OPS, f)) return f === 'add' ? plusChain(x(0), x(1)) : { type: 'Binary', op: R_OPS[f], left: x(0), right: x(1) };
                switch (f) {
                case 'test': case 'v': case 'n': case 'items': return x(0);
                case 'pow': return math('pow', [x(0), x(1)]);
                case 'idiv': return math('floor', [{ type: 'Binary', op: '/', left: x(0), right: x(1) }]);
                case 'neg': return { type: 'Unary', op: '-', value: x(0) };
                case 'pos': return x(0);
                case 'not': return { type: 'Unary', op: '!', value: x(0) };
                case 'isin': return { type: 'In', item: x(0), container: x(1), negate: false, list: true };
                case 'coalesce': return { type: 'Cond', test: { type: 'Binary', op: '==', left: x(0), right: { type: 'Lit', value: null } }, then: x(1), other: x(0) };
                case 'get': if (lit(1) === 'message' && this.isError(a[0])) return { type: 'ErrText', value: x(0) }; return keyed(x(0), x(1));
                case 'key': return keyed(x(0), x(1));
                case 'at': case 'at1':
                    if (lit(1) === 1 && a[0].type === 'CallExpression') {       // strsplit(x, ", ")[[1]]
                        var cut = a[0].arguments, how = calleeName(a[0].callee);
                        if (how === 'RLang.strsplit' && cut.length >= 2 && ((cut[2] && cut[2].value === true) || (cut[1].type === 'Literal' && isPlainPattern(cut[1].value)))) return mcall(self.expr(cut[0]), 'split', [self.expr(cut[1])]);
                        if (how === 'RLang.call' && cut[0].value === 'strsplit' && cut[1].elements.length === 3 && cut[2].elements[2].value === 'fixed' && cut[1].elements[2].value === true)
                            return mcall(self.expr(cut[1].elements[0]), 'split', [self.expr(cut[1].elements[1])]);
                    }
                    return { type: 'Index', object: x(0), index: addConst(x(1), -1) };
                case 'cell': return typeof lit(2) === 'string' ? keyed({ type: 'Index', object: x(0), index: addConst(x(1), -1) }, x(2)) : rFn('sub2', [x(0), x(1), x(2)]);
                case 'callm': return { type: 'Call', callee: { type: 'Member', object: x(0), name: lit(1) }, args: a[2].elements.map(function (y) { return self.expr(y); }) };
                case 'callf': return { type: 'Call', callee: x(0), args: a[1].elements.map(function (y) { return self.expr(y); }) };
                case 'new_env': return { type: 'Object', props: [] };
                case 'tryError': return { type: 'ErrText', value: x(0) };
                case 'append1': return rFn('c', [x(0), x(1)]);
                case 'dots': case 'spread': throw new ConvertError('a variable number of arguments (...)');
                case 'nse': case 'formula': throw new ConvertError('column names without a table (' + f + ')');
                }
            }
            if (f === 'call' && typeof lit(0) === 'string' && a[1].type === 'ArrayExpression' && a[2] && a[2].type === 'ArrayExpression') {
                var named = {}, rest = [];
                a[1].elements.forEach(function (y, i) { var n = a[2].elements[i] ? a[2].elements[i].value : ''; if (n) named[n] = self.expr(y); else rest.push(self.expr(y)); });
                var special = rNamed(lit(0), rest, named);
                if (special) return special;
            }
            var args = a.map(function (y) { return self.expr(y); });
            if (f === 'Sys_time' && !args.length) return { type: 'Call', callee: { type: 'Id', name: 'Now' }, args: [] };
            switch (args.length ? f : '') {
            case 'combine': return rFn('c', args);
            case 'c': if (args.every(singleValue)) return { type: 'Array', items: args }; break;
            case 'list': return { type: 'Array', items: args };
            case 'print': return { type: 'Print', args: [args[0]] };
            case 'message': return { type: 'Print', args: [rJoin(args, '')] };
            case 'warning': return { type: 'Print', args: [rJoin([{ type: 'Lit', value: 'Warning: ' }].concat(args), '')] };
            case 'cat': { var line = rLine(args, ' '); if (line) return line; break; }
            case 'paste0': if (args.every(singleValue)) return rJoin(args, ''); break;
            case 'paste': if (args.every(singleValue)) return rJoin(args, ' '); break;
            case 'length': case 'nrow': return { type: 'Len', value: args[0] };
            case 'nchar': return { type: 'Len', value: args[0], text: true };
            case 'as_character': return { type: 'Cast', to: 'string', value: args[0] };
            case 'as_numeric': case 'as_double': return { type: 'Cast', to: 'double', value: args[0] };
            case 'as_integer': return { type: 'Cast', to: 'int', value: args[0] };
            case 'toupper': return mcall(args[0], 'toUpperCase', []);
            case 'tolower': return mcall(args[0], 'toLowerCase', []);
            case 'trimws': if (args.length === 1) return mcall(args[0], 'trim', []); break;
            case 'is_null': case 'is_na': return { type: 'Binary', op: '==', left: args[0], right: { type: 'Lit', value: null } };
            case 'isTRUE': return args[0];
            case 'inherits': if (lit(1) === 'try-error') throw new ConvertError('the class of an error'); break;
            case 'conditionMessage': return { type: 'ErrText', value: args[0] };
            case 'abs': case 'sqrt': case 'floor': case 'exp': case 'sin': case 'cos': case 'tan': return math(f, args);
            case 'ceiling': return math('ceil', args);
            case 'round': return args.length === 1 ? { type: 'Call', callee: { type: 'Id', name: 'Round' }, args: [args[0], { type: 'Lit', value: 0 }] } : math('round', args);
            case 'max': case 'min': if (args.length > 1) return math(f, args); break;
            case 'log': if (args.length === 1) return math('log', args); break;
            case 'names': if (args.length === 1) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Object' }, name: 'keys' }, args: args }; break;
            case 'setNames': if (args.length === 2 && ((args[0].type === 'Array' && !args[0].items.length) || isCall(a[0], 'RLang.list')) && isCall(a[1], 'RLang.character')) return { type: 'Object', props: [] }; break;
            case 'substring': case 'substr':
                if (args.length === 3 && f === 'substring') return mcall(args[0], 'substring', [addConst(args[1], -1), args[2]]);
                if (args.length === 3 && args[1].type === 'Lit' && args[2].type === 'Lit') return mcall(args[0], 'substring', [addConst(args[1], -1), args[2]]);
                if (args.length === 2) return mcall(args[0], 'substring', [addConst(args[1], -1)]);
                break;
            case 'el': if (a[1].type === 'Identifier' && this.keyNames && has(this.keyNames, a[1].name)) return { type: 'Index', object: args[0], index: args[1] }; break;
            case 'format': {
                var day = args.length === 2 && typeof lit(1) === 'string' ? datePattern(lit(1)) : null;
                if (day) return { type: 'Call', callee: { type: 'Id', name: 'Format' }, args: [args[0], { type: 'Lit', value: day }] };
                break;
            }
            case 'sprintf': { var filled = typeof lit(0) === 'string' && args.every(singleValue) ? rFilled(lit(0), args.slice(1)) : null; if (filled) return filled; break; }
            case 'gsub': if (args.length === 3 && args[1].type === 'Lit' && isPlainPattern(lit(0)) && String(lit(1)).indexOf('\\') < 0) return { type: 'ReplaceAll', value: args[2], find: args[0], repl: args[1] }; break;
            }
            return rFn(f, args);
        },
        // calls that are statements; undefined: an ordinary call
        rStatement: function (f, e, loc) {
            var a = e.arguments;
            if (f === 'formals' || f === 'warn') return null;
            if (f === 'stop' && a.length === 1) return { type: 'Throw', value: this.expr(a[0]), loc: loc };
            if (f === 'tryError') return a[1] && a[1].value === true ? null : { type: 'Print', args: [this.expr(e)], loc: loc };
            return undefined;
        },
        // x = __R.setn(x, i, v)  ->  x[i - 1] = v
        rChange: function (target, value, loc) {
            var self = this;
            if (value.type !== 'CallExpression') return null;
            if (calleeName(value.callee) === 'withItem' && sameNode(target, value.arguments[0]))
                return { type: 'Assign', op: '=', target: { type: 'Index', object: this.expr(target), index: this.expr(value.arguments[1]) }, value: this.expr(value.arguments[2]), loc: loc };
            var m = /^(?:__R|RLang)\.(setm|setn1?|setk1?|setel|setcell|push|append1)$/.exec(calleeName(value.callee) || '');
            if (!m || !sameNode(target, value.arguments[0])) return null;
            if (this.shapes && (this.shapes.of(value.arguments[0]) === 'df' || (/^set(m|k1?|cell)$/.test(m[1]) && this.shapes.many(value.arguments[0])))) return null;
            var a = value.arguments, f = m[1], v = a[a.length - 1], elem = null;
            if (this.shapes && /^set/.test(f) && v.type === 'Identifier' && v.name === 'undefined' && a[0].type === 'Identifier') throw new ConvertError('an element that is removed with NULL');
            var goTo = function (node) {                      // a change inside the element: x$a[2] <- v
                if (v.type === 'CallExpression' && sameNode(node, v.arguments[0])) { var inner = self.rChange(node, v, loc); if (inner) return inner; }
                return null;
            };
            var get = function (name, args) { return call(member(id('__R'), name), args); };
            if (f === 'push' || f === 'append1') return { type: 'Expr', expr: mcall(this.expr(target), 'push', [this.expr(v)]), loc: loc };
            if (f === 'setel' || (f === 'setcell' && !(a[2].type === 'Literal' && typeof a[2].value === 'string'))) return null;
            if (f === 'setm' || f === 'setk' || f === 'setk1') elem = goTo(get('get', [a[0], a[1]])) || goTo(get('key', [a[0], a[1]])) || goTo(get('el', [a[0], a[1]]));
            else if (f !== 'setcell') elem = goTo(get('at', [a[0], a[1]])) || goTo(get('at1', [a[0], a[1]]));
            if (elem) return elem;
            var place = f === 'setcell' ? this.expr(get('cell', [a[0], a[1], a[2]])) : this.expr(get(/^setn/.test(f) ? 'at' : 'key', [a[0], a[1]]));
            var out = { type: 'Assign', op: '=', target: place, value: this.expr(v), loc: loc };
            if (/^setn/.test(f)) out.grows = rFn('setel', [this.expr(a[0]), this.expr(a[1]), this.expr(v)]);   // Python lists do not grow by themselves
            return out;
        },
        // y <- sapply(x, function(v) v * 2)  ->  a loop
        mapped: function (init, name, loc) {
            if (init.type !== 'CallExpression' || init.arguments.length !== 2) return null;
            var m = /^RLang\.(sapply|lapply|Filter)$/.exec(calleeName(init.callee) || '');
            if (!m) return null;
            var list = init.arguments[m[1] === 'Filter' ? 1 : 0], fn = init.arguments[m[1] === 'Filter' ? 0 : 1];
            if (fn.type !== 'FunctionExpression' || fn.params.length !== 1 || fn.params[0].name === name) return null;
            var body = fn.body.body, last = body[body.length - 1], v = fn.params[0].name;
            if (!last || last.type !== 'ReturnStatement' || !last.argument) return null;
            for (var i = 0; i < body.length - 1; i++) if (hasReturn(body[i])) return null;
            var stmts = this.list(body.slice(0, -1)), value = this.expr(last.argument);
            var push = { type: 'Expr', expr: mcall({ type: 'Id', name: name }, 'push', [m[1] === 'Filter' ? { type: 'Id', name: v } : value]), loc: last.loc };
            if (m[1] === 'Filter') push = { type: 'If', test: value, then: [push], alt: null, elseIf: false, loc: last.loc };
            var from = isCall(list, 'RLang.colon') ? this.expr(list.arguments[0]) : isCall(list, 'RLang.seq_len') || isCall(list, 'RLang.seq_along') ? { type: 'Lit', value: 1 } : null;
            if (from) {
                var to = isCall(list, 'RLang.colon') ? this.expr(list.arguments[1]) : isCall(list, 'RLang.seq_len') ? this.expr(list.arguments[0]) : { type: 'Len', value: this.expr(list.arguments[0]) };
                return [{ type: 'ForRange', name: v, from: from, to: to, step: null, inclusive: true, body: stmts.concat([push]), loc: loc }];
            }
            return [{ type: 'ForEach', name: v, iter: this.expr(list), body: stmts.concat([push]), loc: loc }];
        },
        // if (a <= b) for (i in a:b)  is what a counting loop of the other languages looks like in R
        guardedLoop: function (s) {
            var t = s.test, body = s.consequent.type === 'BlockStatement' ? s.consequent.body : [s.consequent];
            if (s.alternate || body.length !== 1 || body[0].type !== 'ForStatement') return null;
            if (isCall(t, '__R.test')) t = t.arguments[0];
            var l, r, op;
            if (t.type === 'BinaryExpression') { l = t.left; r = t.right; op = t.operator; }
            else if (isCall(t, '__R.le') || isCall(t, '__R.ge')) { l = t.arguments[0]; r = t.arguments[1]; op = isCall(t, '__R.le') ? '<=' : '>='; }
            else return null;
            var loop = this.stmt(body[0]);
            if (loop.type !== 'ForRange' || !loop.inclusive || (op !== '<=' && op !== '>=')) return null;
            var plain = function (x) { return JSON.stringify(x, function (k, v) { return k === 'parens' || k === 'loc' ? undefined : v; }); };
            var same = plain(this.expr(l)) === plain(loop.from) && plain(this.expr(r)) === plain(loop.to);
            if (same && op === '>=') loop.step = { type: 'Lit', value: -1 };
            return same ? loop : null;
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
                if (itDecl.init && isCall(itDecl.init, '__iter') && isCall(itDecl.init.arguments[0], '__R.items') && isCall(itDecl.init.arguments[0].arguments[0], 'RLang.names')) {
                    this.keyNames = this.keyNames || {};
                    this.keyNames[decls[0].id.name] = true;
                }
                if (itDecl.init && isCall(itDecl.init, '__iter'))
                    return { type: 'ForEach', name: decls[0].id.name, iter: this.expr(itDecl.init.arguments[0]), body: this.block(s.body), loc: s.loc };
            }
            // translator VBA For: for (var r = a, __e1 = b, __s1 = step; cond; r += __s1)
            if (s.init && s.init.type === 'VariableDeclaration' && s.init.declarations.length === 3 && /^__e\d+$/.test(s.init.declarations[1].id.name)) {
                var d = s.init.declarations;
                var step = isCall(d[2].init, '__R.dir') ? null : this.expr(d[2].init);
                if (step && step.type === 'Unary' && step.op === '-' && step.value.type === 'Lit') step = { type: 'Lit', value: -step.value.value };
                if (step && step.type === 'Lit' && step.value === 1) step = null;
                var downTo = zeroBased(this.expr(d[0].init), this.expr(d[1].init), step, d[0].id.name, s.body);
                if (downTo) return { type: 'ForRange', name: d[0].id.name, from: { type: 'Lit', value: 0 }, to: downTo, step: null, inclusive: false, body: this.block(s.body), loc: s.loc };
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
                if (e.name === '__err' && this.lang === 'r') return { type: 'Id', name: 'e' };
                if (e.name === '__dots') throw new ConvertError('a variable number of arguments (...)');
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
                if (!e.computed && e.object.type === 'Identifier' && e.object.name === 'Err' && e.property.name === 'Description' && this.vbaError) return { type: 'ErrText', value: { type: 'Id', name: this.vbaError } };
                if (!e.computed && e.object.type === 'Identifier' && e.object.name === 'js' && this.source && this.source.python) return { type: 'Id', name: e.property.name };
                var obj = this.expr(e.object);
                if (!e.computed) {
                    var name = e.property.name;
                    if ((name === 'message' || name === 'Message') && this.isError(e.object)) return { type: 'ErrText', value: obj };
                    if (e.object.type === 'Identifier' && /^(RLang|__R)$/.test(e.object.name)) return { type: 'Member', object: { type: 'Id', name: 'RLang' }, name: has(R_OTHER, name) ? R_OTHER[name] : name };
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
            case 'FunctionExpression': return this.lifted(e);
            case 'ThisExpression': throw new ConvertError('"this"');
            case 'SequenceExpression': throw new ConvertError('comma expressions');
            }
            throw new ConvertError(e.type);
        },
        isError: function (n) { return n.type === 'Identifier' && !!this.errors && this.errors[n.name] === true; },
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
            if (name && (this.lang === 'r' ? /^(__R|RLang)\.\w+$/ : /^RLang\.\w+$/).test(name)) return this.rCall(name.replace(/^\w+\./, ''), /^__R/.test(name), e.arguments, e);
            if (e.callee.type === 'MemberExpression' && !e.arguments.length && /^(getMessage|what|toString)$/.test(e.callee.property.name) && this.isError(e.callee.object))
                return { type: 'ErrText', value: this.expr(e.callee.object) };
            if (/^(str|String|CStr|__str|String\.valueOf|std\.to_string|Convert\.ToString)$/.test(name || '') && e.arguments.length === 1 && this.isError(e.arguments[0]))
                return { type: 'ErrText', value: this.expr(e.arguments[0]) };
            var isRegexReplace = e.callee.type === 'MemberExpression' && e.arguments.length === 2 && e.arguments[0].type === 'Literal' && e.arguments[0].regex;
            var args = isRegexReplace ? [] : e.arguments.map(function (a) { return self.expr(a); });
            if (name === 'Err.Caught') return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Err' }, name: 'Caught' }, args: [{ type: 'ErrText', value: { type: 'Id', name: 'e' } }] };
            if (name === '__cat') return { type: 'Concat', parts: args };
            if (name === 'orElse' && args.length === 2) return { type: 'Binary', op: '||', left: args[0], right: args[1] };
            if (name === 'plus' && args.length === 2) return { type: 'Binary', op: '+', left: args[0], right: args[1] };
            if (name === 'truthy' && args.length === 1) return args[0];
            if (name === 'itemAt' && args.length === 2) return { type: 'Index', object: args[0], index: args[1] };
            if (name === 'sizeOf' && args.length === 1) return { type: 'Len', value: args[0] };
            if (name === 'holds' && args.length === 2) return { type: 'In', item: args[1], container: args[0], negate: false };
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
            if (name === 'MessageBox.Show' && args.length === 2) return { type: 'Message', text: args[0], title: args[1] };
            if (name === 'JOptionPane.showMessageDialog' && args.length >= 2) return { type: 'Message', text: args[1], title: args.length > 2 ? args[2] : null };
            if (name === 'list' && this.lang === 'python' && args.length === 1 && args[0].type === 'Call' && args[0].callee.type === 'Member' && args[0].callee.name === 'keys' && !args[0].args.length)
                return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Object' }, name: 'keys' }, args: [args[0].callee.object] };
            if (name === 'len' || name === 'Len') return { type: 'Len', value: args[0] };
            if (name === 'Join' && args.length >= 1) return { type: 'Join', list: args[0], sep: args.length > 1 ? args[1] : { type: 'Lit', value: ' ' } };
            if (name === 'CreateObject' && args.length === 1 && /^Scripting\.Dictionary$/i.test(args[0].value)) return { type: 'Object', props: [] };
            if ((name === 'Application.Max' || name === 'Application.Min') && args.length > 1) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: name === 'Application.Max' ? 'max' : 'min' }, args: args };
            if (name === 'Mid' && args.length > 1 && args.slice(1).every(function (x) { return x.type === 'Lit' && x.value > 0; }))
                return mcall(args[0], 'substring', [{ type: 'Lit', value: args[1].value - 1 }].concat(args.length > 2 ? [{ type: 'Lit', value: args[1].value - 1 + args[2].value }] : []));
            if (name === 'UCase') return mcall(args[0], 'toUpperCase', []);
            if (name === 'LCase') return mcall(args[0], 'toLowerCase', []);
            if (name === 'Trim') return mcall(args[0], 'trim', []);
            var std = /^std\.(floor|ceil|sqrt|pow|round|abs|fabs|max|min)$/.exec(name || '');
            if (std) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: std[1].replace('fabs', 'abs') }, args: args };
            if (name === 'abs') return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: 'abs' }, args: args };
            if ((name === 'round' || (name === 'Round' && this.lang === 'r')) && args.length === 1) return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'Math' }, name: 'round' }, args: args };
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
                    // replaces every match in these languages, only the first one in JavaScript
                    if (args.length === 2 && ((m === 'replace' && (this.lang === 'python' || this.lang === 'java')) || (m === 'Replace' && (this.lang === 'csharp' || this.lang === 'java'))))
                        return { type: 'ReplaceAll', value: obj, find: args[0], repl: args[1] };
                    if (m === 'join' && args.length === 1 && args[0].type === 'Lit' && obj.type === 'Call' && obj.callee.type === 'Member' && obj.callee.name === 'split' && obj.args.length === 1 && obj.args[0].type === 'Lit' && obj.args[0].value !== '')
                        return { type: 'ReplaceAll', value: obj.callee.object, find: obj.args[0], repl: args[0] };
                    if ((m === 'size' || m === 'Count' || m === 'count' || m === 'length' || m === 'Length') && args.length === 0) return { type: 'Len', value: obj };
                    if (m === 'push' || m === 'push_back' || m === 'Add' || m === 'add' || (m === 'append' && this.source.python)) return mcall(obj, 'push', args);
                    if (m === 'upper' || m === 'ToUpper') return mcall(obj, 'toUpperCase', []);
                    if (m === 'lower' || m === 'ToLower') return mcall(obj, 'toLowerCase', []);
                    if (m === 'get' && this.lang === 'python' && (args.length === 1 || args.length === 2)) {
                        var item = { type: 'Index', object: obj, index: args[0] };
                        return args.length === 1 || isNull(args[1]) ? item : { type: 'Cond', test: { type: 'Binary', op: '==', left: item, right: { type: 'Lit', value: null } }, then: args[1], other: item };
                    }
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
    var R_OPS = { add: '+', minus: '-', mul: '*', div: '/', mod: '%', eq: '==', ne: '!=', lt: '<', gt: '>', le: '<=', ge: '>=', and: '&&', or: '||' };
    // and, or, not... are words of the other languages: RLang.both(a, b) is a & b
    var R_OTHER = { and: 'both', or: 'either', not: 'invert', mod: 'modulo', sub: 'replace_first', 'class': 'class_of' };
    var R_AGAIN = {};
    Object.keys(R_OTHER).forEach(function (k) { R_AGAIN[R_OTHER[k]] = k; });
    function rFn(f, args) { return { type: 'Call', callee: { type: 'Member', object: { type: 'Id', name: 'RLang' }, name: has(R_OTHER, f) ? R_OTHER[f] : f }, args: args }; }
    function keyed(obj, key) {
        if (key.type === 'Lit' && typeof key.value === 'string' && /^[A-Za-z_]\w*$/.test(key.value)) return { type: 'Member', object: obj, name: key.value, key: true };
        return { type: 'Index', object: obj, index: key };
    }
    function shallow(n) { var c = {}; for (var k in n) if (has(n, k)) c[k] = n[k]; return c; }
    // paste() and c() work on every element of a vector: only single values become plain code
    function singleValue(n) {
        if (n.type === 'Array' || n.type === 'Object') return false;
        return !(n.type === 'Call' && n.callee.type === 'Member' && n.callee.object.type === 'Id' && n.callee.object.name === 'RLang' &&
                 !/^(class_of|replace_first|sum|mean|median|max|min|sd|var|format|formatC|prettyNum|sprintf|round|toString|paste|paste0|substr|gsub|sub|class|cor|prod|strrep|chartr|months|weekdays|call|as_Date|Sys_Date|Sys_time|el)$/.test(n.callee.name));
    }
    function rJoin(args, sep) {
        var parts = [{ type: 'Lit', value: '' }];
        args.forEach(function (a, i) {
            if (i && sep) parts.push({ type: 'Lit', value: sep });
            if (a.type === 'Concat') parts = parts.concat(a.parts); else parts.push(a);
        });
        var out = [];
        parts.forEach(function (p) {
            var last = out[out.length - 1];
            if (last && p.type === 'Lit' && typeof p.value === 'string' && last.type === 'Lit' && typeof last.value === 'string') out[out.length - 1] = { type: 'Lit', value: last.value + p.value };
            else out.push(p);
        });
        if (out.length === 1) return out[0];
        return { type: 'Concat', parts: out };
    }
    // cat("Total:", x, "\n") prints one line; without the line break it stays cat()
    function rLine(args, sep) {
        if (!args.every(singleValue)) return null;
        var last = args[args.length - 1];
        if (last.type !== 'Lit' || typeof last.value !== 'string' || !/\n$/.test(last.value)) return null;
        var text = last.value.replace(/\n$/, ''), list = args.slice(0, -1);
        if (text !== '' || !list.length) list.push({ type: 'Lit', value: text });
        return { type: 'Print', args: [rJoin(list, sep)] };
    }
    function numberFormat(x, digits, mark) {
        return { type: 'Call', callee: { type: 'Id', name: 'Format' }, args: [x, { type: 'Lit', value: (mark ? '#,##0' : '0') + (digits > 0 ? '.' + new Array(digits + 1).join('0') : '') }] };
    }
    // calls with named arguments: paste(a, b, sep = "-"), format(x, nsmall = 2), formatC(x, format = "f", digits = 2)
    // "%d/%m/%Y" -> "dd/mm/yyyy"
    var DATE_PARTS = { Y: 'yyyy', y: 'yy', m: 'mm', d: 'dd', H: 'hh', M: 'nn', S: 'ss', B: 'mmmm', b: 'mmm', A: 'dddd', a: 'ddd' };
    function datePattern(p) {
        if (p.indexOf('%') < 0) return null;
        var ok = !/[A-Za-z]/.test(p.replace(/%[A-Za-z]/g, '')), out = p.replace(/%([A-Za-z%])/g, function (all, c) { if (!has(DATE_PARTS, c)) ok = false; return DATE_PARTS[c]; });
        return ok ? out : null;
    }
    function rDatePattern(p) {        // and back; null: not a pattern of a date
        if (/[#0]/.test(p) || !/(yy|mm|dd|hh)/i.test(p)) return null;
        var names = { yyyy: 'Y', yy: 'y', mmmm: 'B', mmm: 'b', mm: 'm', dddd: 'A', ddd: 'a', dd: 'd', hh: 'H', nn: 'M', ss: 'S' }, ok = true, hour = false;
        var out = p.replace(/([A-Za-z])\1*/g, function (part) {
            var k = part.toLowerCase();
            if (k === 'hh') hour = true;
            if (k === 'mm' && hour && part === 'mm') { hour = false; return '%M'; }      // hh:mm
            if (!has(names, k)) ok = false;
            return '%' + names[k];
        });
        return ok ? out : null;
    }
    // sprintf("%s has %d items, %.2f", ...) with a pattern that joining texts can express
    function rFilled(pattern, values) {
        var parts = [{ type: 'Lit', value: '' }], at = 0, k = 0, m, re = /%(%|s|d|i|\.(\d+)f)/g;
        if (/%(?!%|s|d|i|\.\d+f)/.test(pattern.replace(/%%/g, ''))) return null;
        while ((m = re.exec(pattern))) {
            var text = pattern.substring(at, m.index) + (m[1] === '%' ? '%' : '');
            if (text) parts.push({ type: 'Lit', value: text });
            at = re.lastIndex;
            if (m[1] === '%') continue;
            if (k >= values.length) return null;
            var v = values[k++];
            parts.push(m[2] !== undefined ? mcall(v, 'toFixed', [{ type: 'Lit', value: Number(m[2]) }]) : v);
        }
        if (k !== values.length) return null;
        if (at < pattern.length) parts.push({ type: 'Lit', value: pattern.substring(at) });
        return parts.length === 2 && parts[1].type === 'Call' ? parts[1] : { type: 'Concat', parts: parts };
    }
    function isPlainPattern(s) { return typeof s === 'string' && s !== '' && !/[\\.*+?()\[\]{}|^$]/.test(s); }
    function rNamed(f, rest, named) {
        var names = Object.keys(named), text = function (n) { return named[n] && named[n].type === 'Lit' ? named[n].value : undefined; };
        if (f === 'paste' || f === 'paste0') {
            if (names.length === 1 && names[0] === 'collapse' && rest.length === 1) return { type: 'Join', list: rest[0], sep: named.collapse };
            if (names.length === 1 && names[0] === 'sep' && typeof text('sep') === 'string' && rest.every(singleValue)) return rJoin(rest, text('sep'));
        }
        if (f === 'cat' && names.length === 1 && typeof text('sep') === 'string') return rLine(rest, text('sep'));
        if (f === 'gsub' && rest.length === 3 && names.length === 1 && text('fixed') === true) return { type: 'ReplaceAll', value: rest[2], find: rest[0], repl: rest[1] };
        var mark = text('big.mark') === ',';
        if (named['big.mark'] && !mark) return null;
        if (f === 'formatC' && rest.length === 1 && names.every(function (n) { return n === 'format' || n === 'digits' || n === 'big.mark'; })) {
            if (text('format') === 'f' && typeof text('digits') === 'number') return numberFormat(rest[0], text('digits'), mark);
            if (text('format') === 'd' && !named.digits) return numberFormat(rest[0], 0, mark);
        }
        if (f === 'format' && rest.length === 1 && typeof text('nsmall') === 'number' && names.every(function (n) { return n === 'nsmall' || n === 'big.mark'; })) {
            var v = rest[0];      // format(round(x, 2), nsmall = 2)
            if (v.type === 'Call' && v.callee.type === 'Member' && v.callee.object.name === 'Math' && v.callee.name === 'round' && (v.args.length === 1 ? 0 : v.args[1].value) <= text('nsmall'))
                return numberFormat(v.args[0], text('nsmall'), mark);
        }
        return null;
    }
    function sameNode(a, b) {
        if (!a || !b) return false;
        if (a.type === 'ParenthesizedExpression') return sameNode(a.expression, b);
        if (b.type === 'ParenthesizedExpression') return sameNode(a, b.expression);
        if (a.type !== b.type) return false;
        switch (a.type) {
        case 'Identifier': return a.name === b.name;
        case 'Literal': return a.value === b.value;
        case 'MemberExpression': return !!a.computed === !!b.computed && sameNode(a.object, b.object) && sameNode(a.property, b.property);
        case 'CallExpression': return sameNode(a.callee, b.callee) && a.arguments.length === b.arguments.length && a.arguments.every(function (x, i) { return sameNode(x, b.arguments[i]); });
        case 'BinaryExpression': return a.operator === b.operator && sameNode(a.left, b.left) && sameNode(a.right, b.right);
        }
        return false;
    }
    function hasReturn(n) {
        if (!n || typeof n !== 'object' || n.type === 'FunctionExpression') return false;
        if (n.type === 'ReturnStatement') return true;
        for (var k in n) if (k !== 'loc' && has(n, k) && hasReturn(n[k])) return true;
        return false;
    }
    // R counts from 1: "for (i in seq_len(n) - 1)" is "for (i = 0; i < n; i++)"
    function zeroBased(from, to, step) {
        if (step || from.type !== 'Lit' || from.value !== 0) return null;
        if (to.type === 'Binary' && to.op === '-' && to.right.type === 'Lit' && to.right.value === 1) return to.left;
        return null;
    }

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
        this.kinds = {};
        this.sized = {};
    }
    Writer.prototype = {
        commentPrefix: function () { return this.lang === 'python' || this.lang === 'r' ? '# ' : (this.lang === 'vba' ? "' " : '// '); },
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
        if (L === 'r') return rExpr(w, n, prec);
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
            var parts = textParts(w, n).filter(function (x) { return !(x.type === 'Lit' && x.value === ''); })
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
            if (L === 'vba' && op === '+' && (isStr(n.left) || isStr(n.right) || kindOf(w, n) === 'str')) { lop = '&'; pp = 8; }
            if (L === 'python') {
                lop = { '||': 'or', '&&': 'and' }[op] || op;
                if ((op === '==' || op === '!=') && (isNull(n.left) || isNull(n.right))) {
                    var a = isNull(n.left) ? n.right : n.left;
                    s = E(w, a, 7) + (op === '==' ? ' is None' : ' is not None');
                    return prec > 6 ? '(' + s + ')' : s;
                }
                if (op === '+' && (isStr(n.left) !== isStr(n.right) || (kindOf(w, n) === 'str' && !(kindOf(w, n.left) === 'str' && kindOf(w, n.right) === 'str')))) {
                    return E(w, { type: 'Concat', parts: textParts(w, n) }, prec);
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
        case 'ErrText': {
            var err = E(w, n.value, 13);
            return L === 'python' ? 'str(' + err + ')' : L === 'csharp' ? err + '.Message' : L === 'java' ? err + '.getMessage()' : L === 'cpp' ? err + '.what()' : L === 'vba' ? 'Err.Description' : err + '.message';
        }
        case 'Member':
            // Python dictionaries: o["name"], not o.name
            if (L === 'python' && (n.key || kindOf(w, n.object) === 'obj' || (n.object.type === 'Index' && !/^(Worksheets|Sheets)$/.test(rootOf(n.object))))) return E(w, n.object, 13) + '[' + pyStr(n.name) + ']';
            if (L === 'python' && n.name === 'PI' && n.object.name === 'Math') { w.usesMath = true; return 'math.pi'; }
            return E(w, n.object, 13) + (L === 'cpp' && w.opts.arrowFor && w.opts.arrowFor[rootName(n.object)] && n.object.type === 'Id' ? '->' : '.') + n.name;
        case 'Index':
            if (L === 'python' && !w.place && kindOf(w, n.object) === 'obj') return E(w, n.object, 13) + '.get(' + E(w, n.index, 0) + ')';      // None when the key is missing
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
            if (L === 'vba') return n.text || isStr(n.value) || kindOf(w, n.value) === 'str' ? 'Len(' + E(w, n.value, 0) + ')' : E(w, n.value, 13) + '.Count';
            var isText = n.text || kindOf(w, n.value) === 'str';
            if (L === 'csharp') return E(w, n.value, 13) + (isText ? '.Length' : '.Count');
            if (isText && (L === 'java' || L === 'cpp')) return E(w, n.value, 13) + '.length()';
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
            else if (L === 'vba' && (n.list || kindOf(w, c) === 'arr')) s = (n.negate ? 'Not ' : '') + 'RLang.isin(' + E(w, it, 0) + ', ' + E(w, c, 0) + ')';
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
            n.type === 'ReplaceAll' || n.type === 'ErrText' || (n.type === 'Cond' && isStr(n.then) && isStr(n.other)) ||
            (n.type === 'Call' && n.callee.type === 'Id' && /^(Format|Join|Left|Right|Mid|UCase|LCase|Trim|CStr)$/.test(n.callee.name)) ||
            (n.type === 'Call' && n.callee.type === 'Member' && /^(toUpperCase|toLowerCase|trim|substring|substr|toFixed)$/.test(n.callee.name)));
    }
    function isNull(n) { return n && n.type === 'Lit' && n.value === null; }

    var VBA_JS_GLOBALS = ['Format', 'Left', 'Right', 'Mid', 'InStr', 'Replace', 'Split', 'IsNumeric', 'IsEmpty', 'IsNull', 'Nz', 'Round', 'Now', 'Date',
        'Year', 'Month', 'Day', 'DateAdd', 'DateDiff', 'Worksheets', 'Sheets', 'Range', 'Cells', 'ActiveSheet', 'FormatNumber', 'FormatCurrency', 'Val'];

    function idName(w, name) {
        var L = w.lang;
        if (L === 'python') {
            if (name === 'Infinity') return "float('inf')";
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
            if (L === 'python' && mm === 'pow' && args.length === 2) return '(' + E(w, args[0], 13) + ' ** ' + E(w, args[1], 13) + ')';
            if (L === 'python' && has(MATH_PY, mm)) { if (/^math\./.test(MATH_PY[mm])) w.usesMath = true; return MATH_PY[mm] + '(' + argStr() + ')'; }
            if (L === 'python' && c.object.type === 'Id' && c.object.name === 'Object' && mm === 'keys' && args.length === 1) return 'list(' + E(w, args[0], 13) + '.keys())';
            if (L === 'vba' && has(MATH_VBA, mm)) return MATH_VBA[mm] + '(' + argStr() + ')';
            if (mm === 'round' && args.length === 2 && L !== 'csharp') return 'Round(' + argStr() + ')';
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
                if (L === 'vba' && m === 'toFixed' && args.length <= 1 && (!args.length || args[0].type === 'Lit')) return 'Format(' + E(w, obj, 0) + ', "0' + (args.length && args[0].value > 0 ? '.' + new Array(args[0].value + 1).join('0') : '') + '")';
                if (L === 'vba' && (m === 'substring' || m === 'slice') && args.length && args.every(function (x) { return x.type === 'Lit' && x.value >= 0; }) && (m === 'substring' || kindOf(w, obj) === 'str'))
                    return 'Mid(' + E(w, obj, 0) + ', ' + (args[0].value + 1) + (args.length > 1 ? ', ' + Math.max(args[1].value - args[0].value, 0) : '') + ')';
                if (L === 'vba' && (m === 'toUpperCase' || m === 'toLowerCase' || m === 'trim')) return { toUpperCase: 'UCase', toLowerCase: 'LCase', trim: 'Trim' }[m] + '(' + E(w, obj, 0) + ')';
                if (L === 'python' && m === 'indexOf' && kindOf(w, obj) === 'str') m = 'find';
                if (L === 'python' && m === 'startsWith') m = 'startswith';
                if (L === 'python' && m === 'endsWith') m = 'endswith';
                if (L === 'python' && m === 'toFixed' && args.length <= 1 && (!args.length || args[0].type === 'Lit')) return "'{:." + (args.length ? args[0].value : 0) + "f}'.format(" + E(w, obj, 0) + ')';
                if (L === 'python' && (m === 'slice' || m === 'substring') && args.length) return E(w, obj, 13) + '[' + (args[0] ? E(w, args[0], 0) : '') + ':' + (args[1] ? E(w, args[1], 0) : '') + ']';
            }
            var target = E(w, obj, 13) + (L === 'cpp' && w.opts.arrowFor && obj.type === 'Id' && w.opts.arrowFor[obj.name] ? '->' : '.') + m;
            if (L === 'vba' && statement) return vbaStatementCall(target, args.length ? argStr() : '');
            return target + '(' + argStr() + ')';
        }
        if (L === 'python' && c.type === 'Member' && c.object.type === 'Id' && c.object.name === 'RLang' && args.some(function (a) { return a.type === 'Id' && has(w.opts.pyFunctions, a.name); }))
            throw new ConvertError('a function given to a function of R');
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

    // -----------------------------------------------------------------------------------------
    // What is known about the variables: 'str', 'num', 'bool', 'arr', 'obj' or null
    // -----------------------------------------------------------------------------------------
    var TEXT_PROPS = /^(text|title|html|currentText|caption|subtitle|name|type|Text|Title|Caption)$/;
    function joinKinds(a, b) { return a === undefined ? b : a === b ? a : null; }
    function kindOf(w, n) {
        if (!n) return null;
        switch (n.type) {
        case 'Lit': return typeof n.value === 'string' ? 'str' : typeof n.value === 'number' ? 'num' : typeof n.value === 'boolean' ? 'bool' : null;
        case 'Concat': case 'Join': case 'ReplaceAll': case 'ErrText': return 'str';
        case 'Cast': return n.to === 'string' ? 'str' : 'num';
        case 'Len': return 'num';
        case 'In': return 'bool';
        case 'Array': return 'arr';
        case 'Object': return 'obj';
        case 'Unary': return n.op === '!' ? 'bool' : 'num';
        case 'Cond': return joinKinds(kindOf(w, n.then), kindOf(w, n.other));
        case 'Id': return has(w.kinds, n.name) ? w.kinds[n.name] : w.moduleKinds && has(w.moduleKinds, n.name) ? w.moduleKinds[n.name] : null;
        case 'Member':
            if (n.object.type === 'Id' && has(w.opts.known || {}, n.object.name)) return TEXT_PROPS.test(n.name) ? 'str' : /^(checked|enabled|visible|Checked|Enabled|Visible)$/.test(n.name) ? 'bool' : /^(currentIndex|width|height|x|y)$/.test(n.name) ? 'num' : null;
            return null;
        case 'Binary': {
            var a = kindOf(w, n.left), b = kindOf(w, n.right);
            if (/^(==|!=|<|>|<=|>=)$/.test(n.op)) return 'bool';
            if (n.op === '&&' || n.op === '||') return a === 'bool' && b === 'bool' ? 'bool' : null;
            if (n.op === '+') return a === 'str' || b === 'str' ? 'str' : a === 'num' && b === 'num' ? 'num' : null;
            return 'num';
        }
        case 'Call': {
            var c = n.callee;
            if (c.type === 'Id') {
                if (w.functionKinds && has(w.functionKinds, c.name)) return w.functionKinds[c.name];
                if (/^(Format|Left|Right|Mid|UCase|LCase|Trim|CStr|FormatNumber|FormatCurrency|FormatPercent|FormatDateTime|InputBox|StrReverse|Chr|Hex)$/.test(c.name)) return 'str';
                if (/^(IsNumeric|IsEmpty|IsNull|IsDate|IsArray)$/.test(c.name)) return 'bool';
                if (/^(InStr|InStrRev|Year|Month|Day|Hour|Minute|Second|DateDiff|Val|Round|UBound|LBound|Abs|Int|Fix|Sqr|Rnd|Timer|Asc)$/.test(c.name)) return 'num';
                return c.name === 'Split' ? 'arr' : null;
            }
            if (c.type !== 'Member') return null;
            var m = c.name, o = c.object.type === 'Id' ? c.object.name : '';
            if (o === 'Math' || o === 'math') return 'num';
            if (o === 'db') return /^(query|rows|table|tables|columns)$/.test(m) ? 'arr' : m === 'count' ? 'num' : m === 'hasTable' ? 'bool' : null;
            if (o === 'app' && m === 'confirm') return 'bool';
            if (o === 'excel' && /^(read|readObjects|sheets)$/.test(m)) return 'arr';
            if (o === 'auth' && /^(login|hasRole|canOpen|isLoggedIn|admin|loginWithFace|loginWithFingerprint|hasFace|hasFingerprint)$/.test(m)) return 'bool';
            if (o === 'Object' && m === 'keys') return 'arr';
            if (/^(toUpperCase|toLowerCase|trim|substring|substr|toFixed|toLocaleString|charAt|padStart|repeat|replace)$/.test(m)) return 'str';
            if (/^(split|slice|concat|filter|map|sort|reverse)$/.test(m)) return m === 'slice' && kindOf(w, c.object) === 'str' ? 'str' : 'arr';
            if (/^(startsWith|endsWith|containsKey|ContainsKey|hasOwnProperty)$/.test(m)) return 'bool';
            if (m === 'indexOf' || m === 'lastIndexOf') return 'num';
            return null;
        }
        }
        return null;
    }
    function isKeys(n) { return n.type === 'Call' && n.callee.type === 'Member' && n.callee.object.name === 'Object' && n.callee.name === 'keys'; }
    function rootOf(n) { while (n && (n.type === 'Member' || n.type === 'Index')) n = n.object; return n && n.type === 'Id' ? n.name : ''; }
    function findKinds(w, body, params, fn) {
        w.kinds = {};
        w.sized = {};
        for (var round = 0; round < 3; round++) {
            var found = {};
            var note = function (name, k) { if (k || round) found[name] = joinKinds(has(found, name) ? found[name] : undefined, k); };
            (function walk(list) {
                (list || []).forEach(function (s) {
                    if (!s) return;
                    if (s.type === 'Var' && s.init && !isNull(s.init)) note(s.name, kindOf(w, s.init));
                    if (s.type === 'Assign' && s.target.type === 'Id') {
                        if (s.op !== '=') note(s.target.name, kindOf(w, { type: 'Binary', op: s.op.charAt(0), left: s.target, right: s.value }));
                        else if (!isNull(s.value)) note(s.target.name, kindOf(w, s.value));
                    }
                    var made = s.type === 'Var' ? s.init : s.type === 'Assign' && s.target.type === 'Id' ? s.value : null;
                    if (made && !(made.type === 'Array' && !made.items.length)) w.sized[s.name || s.target.name] = true;
                    if (s.type === 'ForRange') note(s.name, 'num');
                    if (s.type === 'ForEach') note(s.name, isKeys(s.iter) ? 'str' : s.iter.type === 'Array' && s.iter.items.length ? s.iter.items.map(function (x) { return kindOf(w, x); }).reduce(joinKinds) : null);
                    ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                    if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
                });
            })(body);
            params.forEach(function (p, i) {
                var k = w.paramKinds && fn && has(w.paramKinds, fn) ? w.paramKinds[fn][i] || null : null;
                found[p] = has(found, p) ? joinKinds(k, found[p]) : k;
            });
            (function walk(list) {       // declared here, nothing known: not the module variable of the same name
                (list || []).forEach(function (s) {
                    if (!s) return;
                    if (s.type === 'Var' && !has(found, s.name)) found[s.name] = null;
                    ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                });
            })(body);
            w.kinds = found;
        }
        // an empty list that is filled later grows
        (function walk(list) {
            (list || []).forEach(function (s) {
                if (!s) return;
                var init = s.type === 'Var' ? s.init : s.type === 'Assign' && s.target.type === 'Id' ? s.value : null;
                if (init && init.type === 'Array' && !init.items.length) w.sized[s.name || s.target.name] = false;
                ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
            });
        })(body);
    }

    // What the module's functions return, and what their parameters are in every call of the module.
    // A parameter without calls is a number when the function calculates with it.
    function findFunctionKinds(w, items) {
        var functions = {};
        items.forEach(function (f) { if (f.type === 'Function') functions[f.name] = f; });
        w.functionKinds = {};
        w.paramKinds = {};
        var visit = function (n, fn) {
            if (!n || typeof n !== 'object') return;
            if (Array.isArray(n)) { n.forEach(function (x) { visit(x, fn); }); return; }
            if (n.type === 'Function') return;
            fn(n);
            for (var k in n) if (k !== 'loc' && has(n, k) && n[k] && typeof n[k] === 'object') visit(n[k], fn);
        };
        for (var round = 0; round < 3; round++) {
            var params = {}, returns = {}, seen = {};
            var look = function (n, own) {
                if (n.type === 'Return' && own && n.value && (round || kindOf(w, n.value))) { returns[own] = joinKinds(has(returns, own) ? returns[own] : undefined, kindOf(w, n.value)); }
                if (n.type !== 'Call' || n.callee.type !== 'Id' || !has(functions, n.callee.name)) return;
                var name = n.callee.name;
                params[name] = params[name] || [];
                functions[name].params.forEach(function (p, i) { params[name][i] = joinKinds(params[name][i], n.args[i] ? kindOf(w, n.args[i]) : null); });
                seen[name] = true;
            };
            w.kinds = w.moduleKinds;
            items.forEach(function (s) { if (s.type !== 'Function') visit(s, function (n) { look(n, ''); }); });
            Object.keys(functions).forEach(function (name) {
                findKinds(w, functions[name].body, functions[name].params, name);
                visit(functions[name].body, function (n) { look(n, name); });
            });
            Object.keys(functions).forEach(function (name) {
                if (!seen[name]) params[name] = functions[name].params.map(function () { return null; });
                functions[name].params.forEach(function (p, i) {
                    if (params[name][i]) return;
                    var counts = false, is = function (x) { return x && x.type === 'Id' && x.name === p; };
                    visit(functions[name].body, function (n) {
                        if (n.type === 'Binary' && /^[-*\/%]$/.test(n.op) && (is(n.left) || is(n.right))) counts = true;
                        if (n.type === 'Binary' && /^[<>]=?$/.test(n.op) && ((is(n.left) && kindOf(w, n.right) === 'num') || (is(n.right) && kindOf(w, n.left) === 'num'))) counts = true;
                    });
                    if (counts) params[name][i] = 'num';
                });
            });
            w.paramKinds = params;
            w.functionKinds = returns;
        }
        w.kinds = w.moduleKinds;
    }

    // -----------------------------------------------------------------------------------------
    // R
    // -----------------------------------------------------------------------------------------
    var R_WORDS = /^(if|else|for|while|repeat|function|break|next|TRUE|FALSE|NULL|NA|NaN|Inf|in)$/;
    function rName(name) { return /^[A-Za-z][\w]*$/.test(name) && !R_WORDS.test(name) ? name : '`' + name + '`'; }
    function rStr(s) {
        return '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n').replace(/\r/g, '\\r').replace(/\t/g, '\\t') + '"';
    }
    function rFunctionName(f) {      // RLang.as_numeric is as.numeric()
        if (/^(seq_len|seq_along|rep_len)$/.test(f)) return f;
        if (f === 'as_Date') return 'as.Date';
        return f.replace(/_/g, '.');
    }
    // binding strength in R: || 2, && 3, ! 4, == 5, + 6, * 7, %% 8, : 9, sign 10, ^ 11, $ 13
    var R_PREC = { '||': 2, '&&': 3, '==': 5, '!=': 5, '<': 5, '>': 5, '<=': 5, '>=': 5, '+': 6, '-': 6, '*': 7, '/': 7, '%': 8 };

    function rTest(w, n, prec) {     // a condition: R wants TRUE or FALSE
        if (n.type === 'Binary' && (n.op === '&&' || n.op === '||')) {
            var p = R_PREC[n.op], s = rTest(w, n.left, p) + ' ' + n.op + ' ' + rTest(w, n.right, p + 1);
            return prec > p ? '(' + s + ')' : s;
        }
        if (n.type === 'Unary' && n.op === '!') {
            var turned = { '==': '!=', '!=': '==', '<': '>=', '>': '<=', '<=': '>', '>=': '<' }, v = n.value;
            if (v.type === 'Binary' && has(turned, v.op) && (/=$/.test(v.op) && v.op.length === 2 && /^[!=]/.test(v.op) || (kindOf(w, v.left) === 'num' && kindOf(w, v.right) === 'num')))
                return rExpr(w, { type: 'Binary', op: turned[v.op], left: v.left, right: v.right }, prec);
            if (v.type === 'Unary' && v.op === '!') return rTest(w, v.value, prec);
            var t = '!' + (v.type === 'Binary' ? '(' + rTest(w, v, 0) + ')' : rTest(w, v, 5)); return prec > 4 ? '(' + t + ')' : t;
        }
        if (kindOf(w, n) === 'bool') return rExpr(w, n, prec);
        if (n.type === 'Call' && n.callee.type === 'Member' && n.callee.object.name === 'RLang' && /^(is_|isTRUE|any|all|grepl|identical|inherits|isin|not|and|or|both|either|invert|eq|ne|lt|gt|le|ge)/.test(n.callee.name)) return rExpr(w, n, prec);
        return 'truthy(' + rExpr(w, n, 0) + ')';
    }
    function rIndex(w, n) {          // a position from 0 -> from 1; null when it could be a name
        var k = kindOf(w, n);
        return k === 'num' ? rExpr(w, addConst(n, 1), 0) : k === 'str' ? rExpr(w, n, 0) : null;
    }
    function textParts(w, n) {       // "a" + b + "c" is one paste0()
        if (n.type === 'Cast' && n.to === 'string') return textParts(w, n.value).length > 1 ? textParts(w, n.value) : [n.value];
        if (n.type === 'Concat') return n.parts.reduce(function (list, x) { return list.concat(textParts(w, x)); }, []);
        if (n.type === 'Binary' && n.op === '+' && kindOf(w, n) === 'str') return textParts(w, n.left).concat(textParts(w, n.right));
        return [n];
    }
    function rExpr(w, n, prec) {
        var s, p, a;
        prec = prec || 0;
        if (prec < 0 && (n.type !== 'Object' || n.props.length)) prec = 0;
        switch (n.type) {
        case 'Id':
            if (n.name === 'Infinity') return 'Inf';
            return rName(n.name);
        case 'Lit':
            if (n.value === null) return 'NULL';
            if (n.value === true) return 'TRUE';
            if (n.value === false) return 'FALSE';
            if (typeof n.value === 'number') return n.value < 0 && prec > 6 ? '(' + n.value + ')' : String(n.value);
            return rStr(n.value);
        case 'Concat': {
            var parts = n.parts.filter(function (x) { return !(x.type === 'Lit' && x.value === ''); }).map(function (x) { return x.type === 'Cast' && x.to === 'string' ? x.value : x; });
            if (!parts.length) return '""';
            if (parts.length === 1 && kindOf(w, parts[0]) === 'str') return rExpr(w, parts[0], prec);
            return 'paste0(' + parts.map(function (x) { return rExpr(w, x, 0); }).join(', ') + ')';
        }
        case 'Binary': {
            if (n.op === '&&' || n.op === '||') {
                if (kindOf(w, n) === 'bool') return rTest(w, n, prec);
                if (n.op === '||') return 'orElse(' + rExpr(w, n.left, 0) + ', ' + rExpr(w, n.right, 0) + ')';
                s = 'if (' + rTest(w, n.left, 0) + ') ' + rExpr(w, n.right, 0) + ' else ' + rExpr(w, n.left, 0);
                return prec > 0 ? '(' + s + ')' : s;
            }
            if ((n.op === '==' || n.op === '!=') && (isNull(n.left) || isNull(n.right))) {
                s = (n.op === '!=' ? '!' : '') + 'is.null(' + rExpr(w, isNull(n.left) ? n.right : n.left, 0) + ')';
                return prec > 4 && n.op === '!=' ? '(' + s + ')' : s;
            }
            if (n.op === '+' && kindOf(w, n) === 'str') return rExpr(w, { type: 'Concat', parts: [n.left, n.right] }, prec);
            // text or number? JavaScript joins texts with the same +
            if (n.op === '+' && !kindOf(w, n) && !kindOf(w, n.left) && !kindOf(w, n.right)) return 'plus(' + rExpr(w, n.left, 0) + ', ' + rExpr(w, n.right, 0) + ')';
            p = R_PREC[n.op];
            s = rExpr(w, n.left, p === 5 ? 6 : p) + ' ' + (n.op === '%' ? '%%' : n.op) + ' ' + rExpr(w, n.right, p + 1);
            return prec > p ? '(' + s + ')' : s;
        }
        case 'Unary':
            if (n.op === '!') return rTest(w, n, prec);
            s = n.op + rExpr(w, n.value, 10);
            return prec > 7 ? '(' + s + ')' : s;
        case 'Cond':
            s = 'if (' + rTest(w, n.test, 0) + ') ' + rExpr(w, n.then, 1) + ' else ' + rExpr(w, n.other, n.other.type === 'Cond' ? 0 : 1);
            return prec > 0 ? '(' + s + ')' : s;
        case 'ErrText': return 'conditionMessage(' + rExpr(w, n.value, 0) + ')';
        case 'Member':
            if (n.object.type === 'Id' && n.object.name === 'Math' && n.name === 'PI') return 'pi';
            if (n.object.type === 'Id' && n.object.name === 'RLang') return rFunctionName(has(R_AGAIN, n.name) ? R_AGAIN[n.name] : n.name);
            return rExpr(w, n.object, 13) + '$' + rName(n.name);
        case 'Index': {
            if (kindOf(w, n.object) === 'str') { a = rIndex(w, n.index); if (a && kindOf(w, n.index) === 'num') return 'substr(' + rExpr(w, n.object, 0) + ', ' + a + ', ' + a + ')'; }
            a = rIndex(w, n.index);
            return a === null ? 'itemAt(' + rExpr(w, n.object, 0) + ', ' + rExpr(w, n.index, 0) + ')' : rExpr(w, n.object, 13) + '[[' + a + ']]';
        }
        case 'Array': {
            var kinds = n.items.map(function (x) { return x.type === 'Lit' ? typeof x.value : ''; });
            var plain = n.items.length > 0 && kinds.every(function (k) { return k && k !== 'object' && k === kinds[0]; });
            var ind = w.exprIndent || '', multi = n.items.length > 1 && n.items.some(function (x) { return x.type === 'Object'; }), saved = w.exprIndent;
            if (multi) w.exprIndent = ind + w.indentUnit;
            s = n.items.map(function (x) { return rExpr(w, x, 0); }).join(multi ? ',\n' + ind + w.indentUnit : ', ');
            w.exprIndent = saved;
            return (plain ? 'c(' : 'list(') + (multi ? '\n' + ind + w.indentUnit + s + '\n' + ind : s) + ')';
        }
        case 'Object': {
            if (!n.props.length) return prec === -1 ? 'setNames(list(), character(0))' : 'list()';
            var ind2 = w.exprIndent || '', wide = n.props.length > 3 || n.props.some(function (x) { return x.value.type === 'Array' || x.value.type === 'Object'; }), saved2 = w.exprIndent;
            if (wide) w.exprIndent = ind2 + w.indentUnit;
            s = n.props.map(function (x) { return rName(x.key) + ' = ' + rExpr(w, x.value, 1); }).join(wide ? ',\n' + ind2 + w.indentUnit : ', ');
            w.exprIndent = saved2;
            return 'list(' + (wide ? '\n' + ind2 + w.indentUnit + s + '\n' + ind2 : s) + ')';
        }
        case 'Len': {
            var lk = n.text ? 'str' : kindOf(w, n.value);
            return (lk === 'str' ? 'nchar(' : lk === 'arr' || lk === 'obj' ? 'length(' : 'sizeOf(') + rExpr(w, n.value, 0) + ')';
        }
        case 'Join': return 'paste(' + rExpr(w, n.list, 0) + ', collapse = ' + rExpr(w, n.sep, 0) + ')';
        case 'In': {
            var ck = kindOf(w, n.container), item = rExpr(w, n.item, 9), box = rExpr(w, n.container, 0);
            if (ck === 'arr' || n.list) { s = item + ' %in% ' + rExpr(w, n.container, 9); if (n.negate) return prec > 4 ? '(!' + s + ')' : '!' + s; return prec > 8 ? '(' + s + ')' : s; }
            s = (n.negate ? '!' : '') + (ck === 'str' ? 'grepl(' + rExpr(w, n.item, 0) + ', ' + box + ', fixed = TRUE)' : 'holds(' + box + ', ' + rExpr(w, n.item, 0) + ')');
            return n.negate && prec > 4 ? '(' + s + ')' : s;
        }
        case 'Cast': return (n.to === 'string' ? 'as.character(' : n.to === 'int' ? 'as.integer(' : 'as.numeric(') + rExpr(w, n.value, 0) + ')';
        case 'ReplaceAll': return 'gsub(' + rExpr(w, n.find, 0) + ', ' + rExpr(w, n.repl, 0) + ', ' + rExpr(w, n.value, 0) + ', fixed = TRUE)';
        case 'Call': return rCallText(w, n, prec);
        }
        throw new ConvertError('cannot write ' + n.type);
    }

    var MATH_R = { floor: 'floor', ceil: 'ceiling', abs: 'abs', sqrt: 'sqrt', round: 'round', max: 'max', min: 'min', exp: 'exp', log: 'log', sin: 'sin', cos: 'cos', tan: 'tan',
                   Round: 'round', Abs: 'abs', Sqrt: 'sqrt', Floor: 'floor', Ceiling: 'ceiling', Max: 'max', Min: 'min' };
    function rCallText(w, n, prec) {
        var args = n.args, c = n.callee, s, p;
        var t = function (i) { return rExpr(w, args[i], 0); };
        var list = function (from) { return args.slice(from || 0).map(function (a) { return rExpr(w, a, 1); }).join(', '); };
        if (c.type === 'Member' && c.object.type === 'Id') {
            var o = c.object.name;
            if (o === 'Math' || o === 'math') {
                if (/^pow$/i.test(c.name)) { s = rExpr(w, args[0], 12) + '^' + rExpr(w, args[1], 11); return prec > 11 ? '(' + s + ')' : s; }
                if (c.name === 'random') return 'runif(1)';
                if (has(MATH_R, c.name)) return MATH_R[c.name] + '(' + list() + ')';
            }
            if (o === 'Object' && c.name === 'keys') return 'names(' + list() + ')';
            if (o === 'RLang') {
                var f = has(R_AGAIN, c.name) ? R_AGAIN[c.name] : c.name;
                if (has(R_OPS, f) || f === 'pow' || f === 'isin' || f === 'idiv' || f === 'colon') {
                    var op = f === 'pow' ? '^' : f === 'isin' ? '%in%' : f === 'idiv' ? '%/%' : f === 'colon' ? ':' : f === 'and' ? '&' : f === 'or' ? '|' : f === 'mod' ? '%%' : R_OPS[f];
                    p = f === 'pow' ? 11 : f === 'isin' || f === 'idiv' || f === 'mod' ? 8 : f === 'colon' ? 9 : f === 'and' ? 3 : f === 'or' ? 2 : R_PREC[op];
                    s = rExpr(w, args[0], p === 5 || p === 11 ? p + 1 : p) + (f === 'pow' || f === 'colon' ? op : ' ' + op + ' ') + rExpr(w, args[1], p + 1);
                    return prec > p ? '(' + s + ')' : s;
                }
                if (f === 'neg') return (prec > 7 ? '(' : '') + '-' + rExpr(w, args[0], 10) + (prec > 7 ? ')' : '');
                if (f === 'not') return (prec > 4 ? '(' : '') + '!' + rExpr(w, args[0], 5) + (prec > 4 ? ')' : '');
                if (f === 'v' || f === 'test' || f === 'n' || f === 'items') return rExpr(w, args[0], prec);
                if (f === 'get' && args[1].type === 'Lit') return rExpr(w, args[0], 13) + '$' + rName(String(args[1].value));
                if (f === 'formula' && args.length === 2 && args[1].type === 'Array') {
                    var side = function (l) { return l.items.map(function (y) { return rName(String(y.value)); }); }, lhs = side(args[0]);
                    return (lhs.length > 1 ? 'cbind(' + lhs.join(', ') + ')' : lhs.join('')) + ' ~ ' + side(args[1]).join(' + ');
                }
                if (f === 'el') return rExpr(w, args[0], 13) + '[[' + t(1) + ']]';
                if (f === 'sub1') return rExpr(w, args[0], 13) + '[' + t(1) + ']';
                if (f === 'sub2') return rExpr(w, args[0], 13) + '[' + (isNull(args[1]) ? '' : t(1)) + ', ' + (args[2] && !isNull(args[2]) ? t(2) : '') + (args[3] ? ', drop = ' + t(3) : '') + ']';
                if (f === 'call' && args.length === 3 && args[1].type === 'Array' && args[2].type === 'Array')
                    return rFunctionName(args[0].value) + '(' + args[1].items.map(function (a, i) { var nm = args[2].items[i].value; return (nm ? rName(nm).replace(/`/g, '') + ' = ' : '') + rExpr(w, a, 1); }).join(', ') + ')';
                if (/^(setel|seti|set2|names_set|show|call)$/.test(f)) return 'RLang$' + f + '(' + list() + ')';
                return rFunctionName(f) + '(' + list() + ')';
            }
        }
        if (c.type === 'Member') {
            var obj = c.object, m = c.name, x = function () { return rExpr(w, obj, 0); }, ok = kindOf(w, obj);
            var api = obj.type === 'Id' && (has(w.opts.known, obj.name) || /^(app|db|excel|analysis|report|auth|qr)$/.test(obj.name));
            if (!api) {
                if (m === 'toUpperCase' || m === 'toLowerCase' || m === 'trim') return { toUpperCase: 'toupper', toLowerCase: 'tolower', trim: 'trimws' }[m] + '(' + x() + ')';
                if (m === 'substring' && args.length) return args.length > 1 ? 'substring(' + x() + ', ' + rExpr(w, addConst(args[0], 1), 0) + ', ' + t(1) + ')' : 'substring(' + x() + ', ' + rExpr(w, addConst(args[0], 1), 0) + ')';
                if (m === 'split' && args.length === 1) return 'strsplit(' + x() + ', ' + t(0) + ', fixed = TRUE)[[1]]';
                if (m === 'toFixed' && (!args.length || args[0].type === 'Lit')) return 'sprintf("%.' + (args.length ? args[0].value : 0) + 'f", ' + x() + ')';
                if (m === 'startsWith' || m === 'endsWith') return m + '(' + x() + ', ' + t(0) + ')';
                if (m === 'repeat') return 'strrep(' + x() + ', ' + t(0) + ')';
                if (ok === 'arr' && m === 'reverse') return 'rev(' + x() + ')';
                if (ok === 'arr' && m === 'concat' && args.length === 1) return 'c(' + x() + ', ' + t(0) + ')';
            }
            return rExpr(w, obj, 13) + '$' + rName(m) + '(' + list() + ')';
        }
        if (c.type === 'Id') {
            var name = c.name;
            if (name === 'Format' && args.length === 2 && args[1].type === 'Lit') {
                var when = rDatePattern(String(args[1].value));
                if (when && args[0].type === 'Call' && args[0].callee.name === 'Now') return 'format(' + t(0) + ', ' + rStr(when) + ')';
                var fm = /^(#,##)?0(?:\.(0+))?$/.exec(String(args[1].value));
                if (fm) return 'formatC(' + t(0) + ', format = "f", digits = ' + (fm[2] ? fm[2].length : 0) + (fm[1] ? ', big.mark = ","' : '') + ')';
            }
            if (name === 'Now' && !args.length) return 'Sys.time()';
            if (name === 'Round' && args.length) return 'round(' + list() + ')';
            if (name === 'Date' && !args.length) return 'Sys.Date()';
            return rName(name) + '(' + list() + ')';
        }
        return rExpr(w, c, 13) + '(' + list() + ')';
    }

    // is the variable one of the module (then a function changes it with <<-)?
    function rOuter(w, ctx, name) {
        return !!ctx.fn && !has(ctx.declared, name) && !has(ctx.params, name) && !has(w.opts.known, name) && !/^(app|db|excel|analysis|report|auth|qr|ActiveSheet)$/.test(name);
    }
    function rCount(w, n) {          // 1, 2, ... n
        var k = n.type === 'Len' && !n.text ? kindOf(w, n.value) : null;
        return k === 'arr' || k === 'obj' ? 'seq_along(' + rExpr(w, n.value, 0) + ')' : 'seq_len(' + rExpr(w, n, 0) + ')';
    }
    function rBlock(w, list, ind, ctx) { ctx.depth++; writeBody(w, list, ind, ctx); ctx.depth--; }
    function changesName(list, name) {
        var found = false;
        (function walk(arr) {
            (arr || []).forEach(function (s) {
                if (!s || found) return;
                if ((s.type === 'Assign' && s.target.type === 'Id' && s.target.name === name) || (s.type === 'Var' && s.name === name)) { found = true; return; }
                ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
            });
        })(list);
        return found;
    }

    function rStmt(w, s, ind, ctx, isLast) {
        var out = function (text) { w.out(ind, text + w.trailingComment(lineOf(s))); };
        switch (s.type) {
        case 'Unsupported': w.todo(ind, s.text, s.reason, lineOf(s)); return;
        case 'Var':
            if (s.init === null && has(ctx.declared, s.name)) return;
            ctx.declared[s.name] = true;
            out(rName(s.name) + ' <- ' + (s.init ? rExpr(w, s.init, has(w.keyed || {}, s.name) ? -1 : 0) : 'NULL'));
            return;
        case 'Assign': {
            var value = s.op === '=' ? s.value : { type: 'Binary', op: s.op.charAt(0), left: s.target, right: s.value };
            if (s.op === '+=' && kindOf(w, value) === 'str') value = { type: 'Concat', parts: [s.target].concat(s.value.type === 'Concat' ? s.value.parts : [s.value]) };
            var t = s.target, root = rootOf(t), arrow = root && rOuter(w, ctx, root) && (t.type === 'Id' || has(ctx.globals, root)) ? ' <<- ' : ' <- ';
            if (t.type === 'Id') {
                if (s.maybeDecl && !has(ctx.globals || {}, t.name)) { arrow = ' <- '; ctx.declared[t.name] = true; }
                if (!ctx.fn) ctx.declared[t.name] = true;
                // x = RLang.setel(x, k, v) is x[[k]] <- v
                if (value.type === 'Call' && value.callee.type === 'Member' && value.callee.object.name === 'RLang' && value.args.length && value.args[0].type === 'Id' && value.args[0].name === t.name) {
                    var a = value.args, x = rName(t.name), last = a[a.length - 1];
                    if (value.callee.name === 'setm' && a.length === 3 && a[1].type === 'Lit') { out(x + '$' + rName(String(a[1].value)) + arrow + rExpr(w, last, 0)); return; }
                    if (/^set(el|k)$/.test(value.callee.name) && a.length === 3) { out(x + '[[' + rExpr(w, a[1], 0) + ']]' + arrow + rExpr(w, last, 0)); return; }
                    if (/^set(i|k1|n1)$/.test(value.callee.name) && a.length === 3) { out(x + '[' + rExpr(w, a[1], 0) + ']' + arrow + rExpr(w, last, 0)); return; }
                    if (value.callee.name === 'set2' && a.length === 4) { out(x + '[' + (isNull(a[1]) ? '' : rExpr(w, a[1], 0)) + ', ' + (isNull(a[2]) ? '' : rExpr(w, a[2], 0)) + ']' + arrow + rExpr(w, last, 0)); return; }
                    if (value.callee.name === 'names_set' && a.length === 2) { out('names(' + x + ')' + arrow + rExpr(w, last, 0)); return; }
                }
            }
            if (t.type === 'Index' && rIndex(w, t.index) === null) {      // a position from 0, or a name
                out(rExpr(w, t.object, 13) + arrow + 'withItem(' + rExpr(w, t.object, 0) + ', ' + rExpr(w, t.index, 0) + ', ' + rExpr(w, value, 0) + ')');
                return;
            }
            out(rExpr(w, t, 0) + arrow + rExpr(w, value, t.type === 'Id' && has(w.keyed || {}, t.name) ? -1 : 0));
            return;
        }
        case 'Expr': {
            var e = s.expr;
            if (e.type === 'Call' && e.callee.type === 'Member') {
                var o = e.callee.object, m = e.callee.name, on = rootOf(o);
                var api = o.type === 'Id' && (has(w.opts.known, o.name) || /^(app|db|excel|analysis|report|auth|qr)$/.test(o.name));
                var to = on && rOuter(w, ctx, on) && has(ctx.globals, on) ? ' <<- ' : ' <- ', list = rExpr(w, o, 13);
                if (!api && m === 'push' && e.args.length === 1 && on) { out(list + '[[length(' + list + ') + 1]]' + to + rExpr(w, e.args[0], 0)); return; }
                if (!api && (m === 'put' || m === 'set') && e.args.length === 2 && on && kindOf(w, o) === 'obj') { out(list + '[[' + rExpr(w, e.args[0], 0) + ']]' + to + rExpr(w, e.args[1], 0)); return; }
                if (!api && (m === 'reverse' || m === 'sort') && !e.args.length && kindOf(w, o) === 'arr') { out(list + to + (m === 'sort' ? 'sort(' : 'rev(') + list + ')'); return; }
            }
            // at the top level R prints the value of a call
            var shown = !ctx.fn && e.type === 'Call' && e.callee.type === 'Id' && has(w.functionKinds || {}, e.callee.name);
            out(shown ? 'invisible(' + rExpr(w, e, 0) + ')' : rExpr(w, e, 0));
            return;
        }
        case 'Print': {
            var args = s.args.length > 1 ? joinWithSpaces(s.args) : s.args.length && s.args[0].type === 'Concat' ? s.args[0].parts : s.args;
            args = args.filter(function (x) { return !(x.type === 'Lit' && x.value === ''); }).map(function (x) { return x.type === 'Cast' && x.to === 'string' ? x.value : x; });
            out('message(' + (args.length ? args.map(function (x) { return rExpr(w, x, 1); }).join(', ') : '""') + ')');
            return;
        }
        case 'Message': out('app$message(' + rExpr(w, s.text, 0) + (s.title ? ', ' + rExpr(w, s.title, 0) : '') + ')'); return;
        case 'If': {
            var first = true, cur = s;
            for (;;) {
                w.out(ind, (first ? 'if (' : '} else if (') + rTest(w, cur.test, 0) + ') {' + (first ? w.trailingComment(lineOf(s)) : ''));
                rBlock(w, cur.then, ind + 1, ctx);
                first = false;
                if (cur.alt && cur.elseIf && cur.alt.length === 1 && cur.alt[0].type === 'If') { w.flushComments(ind + 1, lineOf(cur.alt[0])); cur = cur.alt[0]; continue; }
                if (cur.alt && cur.alt.length) { w.out(ind, '} else {'); rBlock(w, cur.alt, ind + 1, ctx); }
                break;
            }
            w.out(ind, '}');
            return;
        }
        case 'ForRange': {
            var step = s.step && s.step.type === 'Unary' && s.step.op === '-' && s.step.value.type === 'Lit' ? { type: 'Lit', value: -s.step.value.value } : s.step;
            var neg = step && step.type === 'Lit' && step.value < 0, lastValue = s.inclusive ? s.to : addConst(s.to, neg ? 1 : -1), name = rName(s.name), n1 = s.from.type === 'Lit' ? s.from.value : null;
            ctx.declared[s.name] = true;
            if (changesName(s.body, s.name)) {                    // the body moves the counter: R's for would not notice
                if (containsContinue(s.body)) throw new ConvertError('a loop that changes its own counter');
                w.out(ind, name + ' <- ' + rExpr(w, s.from, 0));
                w.out(ind, 'while (' + name + (neg ? ' >= ' : ' <= ') + rExpr(w, lastValue, 6) + ') {');
                rBlock(w, s.body, ind + 1, ctx);
                w.out(ind + 1, name + ' <- ' + name + (neg ? ' - ' + (-step.value) : ' + ' + (step ? rExpr(w, step, 7) : '1')));
                w.out(ind, '}');
                return;
            }
            var a1 = rExpr(w, s.from, 10), b1 = rExpr(w, lastValue, 10), head;
            var literal = s.from.type === 'Lit' && lastValue.type === 'Lit';
            if (!step && n1 === 0 && !literal) head = 'for (' + name + ' in ' + rCount(w, addConst(lastValue, 1)) + ' - 1) {';
            else if (!step && n1 === 1 && !literal) head = 'for (' + name + ' in ' + rCount(w, lastValue) + ') {';
            else {
                var values = !step || (neg && step.value === -1) ? a1 + ':' + b1 : 'seq(' + rExpr(w, s.from, 0) + ', ' + rExpr(w, lastValue, 0) + ', by = ' + rExpr(w, step, 0) + ')';
                if (literal && (neg ? s.from.value < lastValue.value : s.from.value > lastValue.value)) return;      // never runs
                head = (literal ? '' : 'if (' + rExpr(w, s.from, 6) + (neg ? ' >= ' : ' <= ') + rExpr(w, lastValue, 6) + ') ') + 'for (' + name + ' in ' + values + ') {';
            }
            w.out(ind, head + w.trailingComment(lineOf(s)));
            rBlock(w, s.body, ind + 1, ctx);
            w.out(ind, '}');
            return;
        }
        case 'ForEach':
            ctx.declared[s.name] = true;
            w.out(ind, 'for (' + rName(s.name) + ' in ' + (kindOf(w, s.iter) === 'obj' ? 'names(' + rExpr(w, s.iter, 0) + ')' : rExpr(w, s.iter, 0)) + ') {' + w.trailingComment(lineOf(s)));
            rBlock(w, s.body, ind + 1, ctx);
            w.out(ind, '}');
            return;
        case 'While':
            w.out(ind, (s.test.type === 'Lit' && s.test.value === true ? 'repeat {' : 'while (' + rTest(w, s.test, 0) + ') {') + w.trailingComment(lineOf(s)));
            rBlock(w, s.body, ind + 1, ctx);
            w.out(ind, '}');
            return;
        case 'DoWhile':
            w.out(ind, 'repeat {');
            rBlock(w, s.body, ind + 1, ctx);
            w.out(ind + 1, 'if (' + rTest(w, { type: 'Unary', op: '!', value: s.test }, 0) + ') break');
            w.out(ind, '}');
            return;
        case 'Break': out('break'); return;
        case 'Continue': out('next'); return;
        case 'Return':
            if (ctx.handler) { out('return(list(' + (s.value ? 'value = ' + rExpr(w, s.value, 0) : '') + '))'); return; }
            out('return(' + (s.value ? rExpr(w, s.value, 0) : '') + ')');
            return;
        case 'Throw': out('stop(' + rExpr(w, s.value, 0) + ')'); return;
        case 'Try': {
            // return() inside error = function(e) only leaves the handler: hand the value on
            var leaves = s.handler && containsReturnNode(s.handler), result = leaves ? freeName(w, ctx, ['failed']) : '';
            w.out(ind, (leaves ? result + ' <- ' : '') + 'tryCatch({');
            rBlock(w, s.body, ind + 1, ctx);
            if (leaves && (!s.body.length || s.body[s.body.length - 1].type !== 'Return')) w.out(ind + 1, 'NULL');
            if (s.handler) {
                var was = ctx.handler;
                w.out(ind, '}, error = function(' + rName(s.param || 'e') + ') {');
                ctx.handler = leaves;
                var saved = ctx.declared, inner = {};
                // variables of the function around are changed with <<-
                ctx.declared = inner;
                ctx.params[s.param || 'e'] = true;
                rBlock(w, s.handler, ind + 1, ctx);
                ctx.declared = saved;
                ctx.handler = was;
                if (leaves && s.handler[s.handler.length - 1].type !== 'Return') w.out(ind + 1, 'NULL');
            }
            if (s.finalizer) { w.out(ind, '}, finally = {'); rBlock(w, s.finalizer, ind + 1, ctx); }
            w.out(ind, '})');
            if (leaves) w.out(ind, 'if (!is.null(' + result + ')) return(' + result + '$value)');
            return;
        }
        case 'Switch': {
            var texts = s.cases.every(function (c) { return c.tests.every(function (x) { return !x || (x.type === 'Lit' && typeof x.value === 'string' && x.value !== ''); }); });
            var mixed = s.cases.some(function (c, i) { return c.tests.indexOf(null) >= 0 && (c.tests.length > 1 || i < s.cases.length - 1); });
            if (texts && !mixed && kindOf(w, s.disc) === 'str') {
                w.out(ind, 'switch(' + rExpr(w, s.disc, 0) + ',' + w.trailingComment(lineOf(s)));
                s.cases.forEach(function (c, i) {
                    c.tests.forEach(function (x, k) { w.out(ind + 1, (x ? rStr(x.value) + ' = ' : '') + (k === c.tests.length - 1 ? '{' : ',')); });
                    rBlock(w, c.body, ind + 2, ctx);
                    w.out(ind + 1, i < s.cases.length - 1 ? '},' : '}');
                });
                w.out(ind, ')');
                return;
            }
            var d = rExpr(w, s.disc, 6), one = true, other = null;
            s.cases.forEach(function (c) {
                var tests = c.tests.filter(function (x) { return x; });
                if (tests.length < c.tests.length) other = c;
                if (!tests.length) return;
                w.out(ind, (one ? 'if (' : '} else if (') + tests.map(function (x) { return d + ' == ' + rExpr(w, x, 6); }).join(' || ') + ') {');
                rBlock(w, c.body, ind + 1, ctx);
                one = false;
            });
            if (one) { if (other) writeBody(w, other.body, ind, ctx); return; }
            if (other) { w.out(ind, '} else {'); rBlock(w, other.body, ind + 1, ctx); }
            w.out(ind, '}');
            return;
        }
        case 'Function': throw new ConvertError('nested functions');
        }
        throw new ConvertError(s.type);
    }
    function containsReturnNode(list) {
        var found = false;
        (function walk(arr) {
            (arr || []).forEach(function (s) {
                if (!s || found) return;
                if (s.type === 'Return') { found = true; return; }
                ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
            });
        })(list);
        return found;
    }

    // ---- statements
    // R has no declarations: "var x; x = 5;" is x <- 5
    function usesName(n, name) {
        if (!n || typeof n !== 'object') return false;
        if ((n.type === 'Id' || n.type === 'Var') && n.name === name) return true;
        for (var k in n) if (k !== 'loc' && has(n, k) && usesName(n[k], name)) return true;
        return false;
    }
    function setLater(w, list, i) {
        var s = list[i], counter = false;
        if (!s || s.type !== 'Var' || (s.init && !isNull(s.init))) return false;
        for (var k = i + 1; k < list.length; k++) {
            var t = list[k];
            if (t.type === 'Assign' && t.op === '=' && t.target.type === 'Id' && t.target.name === s.name) return !usesName(t.value, s.name);
            if (!usesName(t, s.name) && t.name !== s.name) continue;
            if ((t.type !== 'ForRange' && t.type !== 'ForEach') || t.name !== s.name || usesName(t.from, s.name) || usesName(t.to, s.name) || usesName(t.iter, s.name)) return false;
            counter = true;
        }
        return counter;
    }
    function writeBody(w, list, ind, ctx) {
        for (var i = 0; i < list.length; i++) if (ctx.done) return; else if (w.lang === 'vba' && list[i].type === 'Try') { ctx.after = list.slice(i + 1); writeStmt(w, list[i], ind, ctx, i === list.length - 1); } else if (w.lang === 'r' && setLater(w, list, i)) { ctx.declared[list[i].name] = true; } else writeStmt(w, list[i], ind, ctx, i === list.length - 1);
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

    // try/catch at the level of a Sub: On Error GoTo Failed ... Exit Sub ... Failed: ...
    function writeOnError(w, s, ind, ctx, isLast) {
        if (ctx.depth !== 1 || !s.handler || ctx.onError || !ctx.fn) return false;
        var after = ctx.after || [], ends = function (list) { var x = list[list.length - 1]; return !!x && (x.type === 'Return' || x.type === 'Throw'); };
        var final = s.finalizer || [], leaves = ends(s.handler);
        if (final.length && (containsReturnNode(s.body) || containsReturnNode(s.handler.slice(0, -1)))) return false;
        if (after.length && !leaves && (after.length > 8 || containsReturnNode(s.handler))) return false;
        if (/"type":"Try"/.test(JSON.stringify(s.body.concat(s.handler, after)))) return false;
        var label = freeName(w, ctx, ['Failed', 'ErrorHandler', 'OnFailed']);
        ctx.onError = true;
        w.out(ind, 'On Error GoTo ' + label);
        writeBody(w, s.body, ind, ctx);
        if (final.length) { w.out(ind, 'On Error GoTo 0'); writeBody(w, final, ind, ctx); }
        if (after.length) { if (!final.length) w.out(ind, 'On Error GoTo 0'); writeBody(w, after, ind, ctx); }
        if (!ends(after.length ? after : final.length ? final : s.body)) w.out(ind, ctx.isFunction ? 'Exit Function' : 'Exit Sub');
        w.out(Math.max(ind - 1, 0), label + ':');
        var again = withoutPlaces(final.concat(leaves ? [] : after));
        if (leaves) { writeBody(w, s.handler.slice(0, -1), ind, ctx); writeBody(w, again, ind, ctx); ctx.lastLine = true; writeStmt(w, s.handler[s.handler.length - 1], ind, ctx, true); }
        else { writeBody(w, s.handler, ind, ctx); writeBody(w, again, ind, ctx); }
        ctx.done = true;
        return true;
    }
    function writeStmtInner(w, s, ind, ctx, isLast) {
        if (w.lang === 'r') { rStmt(w, s, ind, ctx, isLast); return; }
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
            if (L === 'python' && s.grows && !w.sized[rootOf(s.target)]) { simpleStmt(w, s, ind, E(w, s.grows.args[0], 0) + ' = ' + E(w, s.grows, 0), ctx); return; }
            w.place = true;
            var tgt;
            try { tgt = E(w, s.target, 0); } finally { w.place = false; }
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
            // i <= n - 1  is  i < n
            if (s.inclusive && !step && to.type === 'Binary' && to.op === '-' && to.right.type === 'Lit' && to.right.value === 1 && L !== 'python' && L !== 'vba') {
                s = { type: 'ForRange', name: s.name, from: from, to: to.left, step: null, inclusive: false, body: s.body, loc: s.loc };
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
                var inc = !step ? s.name + '++' : (neg && step.value === -1 ? s.name + '--' : neg ? s.name + ' -= ' + (-step.value) : s.name + ' += ' + stepStr);
                var decl = L === 'javascript' ? 'var ' : 'int ';
                w.out(ind, 'for (' + decl + s.name + ' = ' + E(w, from, 0) + '; ' + s.name + cmp + E(w, to, 7) + '; ' + inc + ') {');
            }
            var hadName = ctx.declared[s.name];
            ctx.declared[s.name] = true;
            ctx.loops.push('For');
            writeBlock(w, L === 'vba' ? withoutContinue(s.body) : s.body, ind + 1, ctx);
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
            writeBlock(w, L === 'vba' ? withoutContinue(s.body) : s.body, ind + 1, ctx);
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
            writeBlock(w, L === 'vba' ? withoutContinue(s.body) : s.body, ind + 1, ctx);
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
                if (!(isLast && ctx.depth === 1 && (!ctx.onError || ctx.lastLine))) w.out(ind, ctx.isFunction ? 'Exit Function' : 'Exit Sub');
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
            if (L === 'vba' && writeOnError(w, s, ind, ctx, isLast)) return;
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

    // VBA has no "continue": "if (a) continue; b" is "If Not a Then b End If"
    function withoutContinue(list) {
        for (var i = 0; i < list.length; i++) {
            var s = list[i];
            if (s.type === 'Continue') return list.slice(0, i);
            if (s.type !== 'If' || !containsContinue([s])) continue;
            var rest = list.slice(i + 1), then = s.then, alt = s.alt || [];
            var ends = function (b) { return b.length > 0 && b[b.length - 1].type === 'Continue'; };
            if (!rest.length) { then = withoutContinue(then); alt = withoutContinue(alt); }
            else if (ends(then) && !containsContinue(then.slice(0, -1)) && (!containsContinue(alt) || ends(alt))) { then = then.slice(0, -1); alt = withoutContinue(ends(alt) ? alt : alt.concat(rest)); }
            else if (ends(alt) && !containsContinue(alt.slice(0, -1)) && !containsContinue(then)) { alt = alt.slice(0, -1); then = withoutContinue(then.concat(rest)); }
            else return list;
            var test = s.test;
            if (!then.length && alt.length) { test = test.type === 'Unary' && test.op === '!' ? test.value : { type: 'Unary', op: '!', value: test }; then = alt; alt = []; }
            return list.slice(0, i).concat([{ type: 'If', test: test, then: then, alt: alt.length ? alt : null, elseIf: false, loc: s.loc }]);
        }
        return list;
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

    // module variables the function gives a new value: Python wants "global count"
    function sharedNames(f, globals) {
        var own = {}, set = {};
        f.params.forEach(function (p) { own[p] = true; });
        (function walk(list) {
            (list || []).forEach(function (s) {
                if (!s) return;
                if (s.type === 'Var') own[s.name] = true;
                if (s.type === 'ForRange' || s.type === 'ForEach') own[s.name] = own[s.name] || !has(globals, s.name);
                if (s.type === 'Assign' && (s.target.type === 'Id' || s.grows)) set[rootOf(s.target)] = true;
                ['then', 'alt', 'body', 'handler', 'finalizer'].forEach(function (k) { if (s[k] && s[k].length !== undefined) walk(s[k]); });
                if (s.cases) s.cases.forEach(function (c) { walk(c.body); });
            });
        })(f.body);
        return Object.keys(set).filter(function (n) { return has(globals, n) && !has(own, n); });
    }
    function writeFunction(w, f, ind, globals) {
        var L = w.lang;
        var ctx = { declared: {}, params: {}, pending: {}, loops: [], fn: f.name, isFunction: hasValueReturn(f.body), depth: 0, globals: globals, sourceLines: w.sourceLines };
        w.locals = ctx.declared;
        var shared = L === 'python' ? sharedNames(f, globals) : [];
        w.usedNames = collectNames(f.body, {});
        f.params.forEach(function (p) { ctx.params[p] = true; ctx.declared[p] = true; });
        findKinds(w, f.body, f.params, f.name);
        var startLine = lineOf(f);
        if (startLine) w.flushComments(ind, startLine);
        var ret = ctx.isFunction;
        if (L === 'python') w.out(ind, 'def ' + f.name + '(' + f.params.map(function (p) { return p + '=None'; }).join(', ') + '):');
        else if (L === 'r') w.out(ind, rName(f.name) + ' <- function(' + f.params.map(rName).join(', ') + ') {');
        else if (L === 'vba') w.out(ind, (ret ? 'Function ' : 'Sub ') + f.name + '(' + f.params.join(', ') + ')');
        else if (L === 'csharp') w.out(ind, 'public ' + (ret ? 'dynamic ' : 'void ') + f.name + '(' + paramList(w, f) + ')');
        else if (L === 'java') w.out(ind, 'public static ' + (ret ? 'Object ' : 'void ') + f.name + '(' + paramList(w, f) + ') {');
        else if (L === 'cpp') w.out(ind, (ret ? 'QVariant ' : 'void ') + f.name + '(' + paramList(w, f) + ') {');
        else w.out(ind, 'function ' + f.name + '(' + f.params.join(', ') + ') {');
        if (L === 'csharp') w.out(ind, '{');
        if (shared.length) w.out(ind + 1, 'global ' + shared.join(', '));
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
        findKinds(w, items, []);
        w.moduleKinds = {};
        w.keyed = {};           // variables with keys that are not known before the program runs: o[text] = v
        (function walk(n) {
            if (!n || typeof n !== 'object') return;
            if (n.type === 'Assign' && n.target.type === 'Index' && n.target.object.type === 'Id' && n.target.index.type !== 'Lit') w.keyed[n.target.object.name] = true;
            for (var k in n) if (k !== 'loc' && has(n, k)) walk(n[k]);
        })(items);
        Object.keys(globals).forEach(function (name) { if (has(w.kinds, name)) w.moduleKinds[name] = w.kinds[name]; });
        findFunctionKinds(w, items);
        var moduleCtx = { declared: {}, params: {}, pending: {}, loops: [], fn: '', depth: 0, globals: {}, sourceLines: sourceLines };
        var prevWasFn = false;
        for (var i = 0; i < items.length; i++) {
            var s = items[i];
            if (s.type !== 'Function') { w.kinds = w.moduleKinds; }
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
        raiser.lang = from;
        if (from === 'r') {
            raiser.shapes = new RShapes(parsed);
            raiser.extra = [];
            raiser.usedNames = {};
            (function names(n) {
                if (!n || typeof n !== 'object') return;
                if (n.type === 'Identifier') raiser.usedNames[n.name] = true;
                for (var k in n) if (k !== 'loc') names(n[k]);
            })(parsed.body);
        }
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
            if (raiser.extra && raiser.extra.length) { Array.prototype.push.apply(items, raiser.extra); raiser.extra = []; }
        }
        if (from === 'python') {
            var made = {};
            items = items.map(function (s) {
                if (s.type !== 'Assign' || !s.maybeDecl || s.target.type !== 'Id' || has(made, s.target.name) || has(known, s.target.name)) return s;
                made[s.target.name] = true;
                return { type: 'Var', name: s.target.name, init: s.value, loc: s.loc };
            });
        }
        if (from === 'vba') items = withoutInitialize(items);
        if (to === 'vba') items = withInitialize(items);
        // statements inside functions that failed to raise were caught per statement below
        var out = writeModule(to, items, parsed.comments, { known: known, pyFunctions: pyFunctions, jsGlobals: jsGlobals }, sourceLines, args.module);
        return out;
    }

    // R: x <- tryCatch({ ... }, error = function(e) { ... }) with a handler of several statements runs
    // the handler as a function; the other languages want its statements in the catch block.
    function plainTries(arr) {
        var out = [];
        for (var i = 0; i < arr.length; i++) {
            var s = arr[i], last = s.type === 'TryStatement' && s.handler && s.handler.body.body.length === 1 ? s.handler.body.body[0] : null;
            var e = last && last.type === 'ExpressionStatement' ? last.expression : null, target = null;
            if (e && e.type === 'AssignmentExpression' && e.operator === '=' && e.left.type === 'Identifier') { target = e.left; e = e.right; }
            while (e && e.type === 'ParenthesizedExpression') e = e.expression;
            var fn = e && e.type === 'CallExpression' ? e.callee : null;
            while (fn && fn.type === 'ParenthesizedExpression') fn = fn.expression;
            if (!fn || fn.type !== 'FunctionExpression' || fn.params.length > 1) { out.push(s); continue; }
            var make = function (body, block, param) {
                return { type: 'TryStatement', loc: s.loc, block: { type: 'BlockStatement', body: block, loc: s.block.loc }, finalizer: s.finalizer,
                         handler: { type: 'CatchClause', param: param || s.handler.param, body: { type: 'BlockStatement', body: body, loc: fn.body.loc } } };
            };
            // failed <- tryCatch({ ...; NULL }, error = function(e) return(list(value = x)));  if (!is.null(failed)) return(failed$value)
            var next = arr[i + 1], back = target ? returned(next, target.name) : false, block = s.block.body, end = block[block.length - 1];
            if (back && end && end.type === 'ExpressionStatement' && end.expression.type === 'AssignmentExpression' && sameNode(end.expression.left, target) && isNothing(end.expression.right)) {
                if (out.length && out[out.length - 1].type === 'VariableDeclaration' && out[out.length - 1].declarations.length === 1 && out[out.length - 1].declarations[0].id.name === target.name) out.pop();
                out.push(make(realReturns(fn.body.body), block.slice(0, -1), fn.params[0]));
                i++;
                continue;
            }
            var body = tailValue(fn.body.body, target);
            out.push(body ? make(body, block, fn.params[0]) : s);
        }
        return out;
    }
    function isNothing(n) { return !n || (n.type === 'Identifier' && n.name === 'undefined') || (n.type === 'Literal' && n.value === null); }
    function returned(s, name) {
        if (!s || s.type !== 'IfStatement' || s.alternate || s.test.type !== 'UnaryExpression' || !isCall(s.test.argument, 'RLang.is_null') || s.test.argument.arguments[0].name !== name) return false;
        var r = s.consequent.type === 'BlockStatement' ? s.consequent.body[0] : s.consequent;
        return r && r.type === 'ReturnStatement' && r.argument && isCall(r.argument, '__R.get') && r.argument.arguments[0].name === name && r.argument.arguments[1].value === 'value';
    }
    function realReturns(n) {        // return list(value = x)  ->  return x
        if (Array.isArray(n)) return n.map(realReturns);
        if (!n || typeof n !== 'object' || n.type === 'FunctionExpression') return n;
        var copy = {};
        for (var k in n) if (has(n, k)) copy[k] = k === 'loc' ? n[k] : realReturns(n[k]);
        if (n.type === 'ReturnStatement') copy.argument = n.argument && isCall(n.argument, 'mapOf') && n.argument.arguments.length === 2 ? n.argument.arguments[1] : null;
        return copy;
    }
    // the statements with "return x" at their ends as "target = x"; null: a return in another place
    function tailValue(list, target) {
        var out = [];
        for (var i = 0; i < list.length; i++) {
            var s = list[i];
            if (s.type === 'ReturnStatement') {
                if (target) out.push({ type: 'ExpressionStatement', loc: s.loc, expression: { type: 'AssignmentExpression', operator: '=', left: target, right: s.argument || { type: 'Literal', value: null } } });
                else if (s.argument && s.argument.type === 'CallExpression') out.push({ type: 'ExpressionStatement', loc: s.loc, expression: s.argument });
                return out;
            }
            if (s.type === 'IfStatement' && hasReturn(s)) {
                var rest = list.slice(i + 1), then = s.consequent.type === 'BlockStatement' ? s.consequent.body : [s.consequent];
                var other = s.alternate ? (s.alternate.type === 'BlockStatement' ? s.alternate.body : [s.alternate]) : [];
                if (rest.length && (!then.length || then[then.length - 1].type !== 'ReturnStatement' || hasReturn({ type: 'x', list: other }))) return null;
                var a = tailValue(then, target), b = tailValue(other.concat(rest), target);
                if (!a || !b) return null;
                out.push({ type: 'IfStatement', test: s.test, loc: s.loc, consequent: { type: 'BlockStatement', body: a, loc: s.loc }, alternate: b.length ? { type: 'BlockStatement', body: b, loc: s.loc } : null });
                return out;
            }
            if (hasReturn(s)) return null;
            out.push(s);
        }
        return out;
    }

    // VBA modules give their variables first values in Class_Initialize
    function withoutInitialize(items) {
        var init = null, vars = {};
        items.forEach(function (s) { if (s.type === 'Function' && /^class_initialize$/i.test(s.name) && !s.params.length) init = s; if (s.type === 'Var') vars[s.name] = s; });
        if (!init) return items;
        var simple = init.body.every(function (s) { return s.type === 'Assign' && s.op === '=' && s.target.type === 'Id' && has(vars, s.target.name); });
        return items.filter(function (s) {
            if (s.type === 'Expr' && s.expr.type === 'Call' && s.expr.callee.type === 'Id' && s.expr.callee.name === init.name) return !simple;
            return !(simple && s === init);
        }).map(function (s) {
            if (simple && s.type === 'Var') init.body.forEach(function (x) { if (x.target.name === s.name) s.init = x.value; });
            return s;
        });
    }
    function withoutPlaces(n) {
        if (Array.isArray(n)) return n.map(withoutPlaces);
        if (!n || typeof n !== 'object') return n;
        var copy = {};
        for (var k in n) if (has(n, k) && k !== 'loc') copy[k] = withoutPlaces(n[k]);
        return copy;
    }
    function withInitialize(items) {
        var vars = [], body = [], rest = [], seenFunction = false;
        items.forEach(function (s) {
            if (s.type === 'Var') {
                vars.push({ type: 'Var', name: s.name, init: null, loc: s.loc });
                if (s.init && !isNull(s.init)) body.push({ type: 'Assign', op: '=', target: { type: 'Id', name: s.name }, value: s.init, loc: seenFunction ? undefined : s.loc });
            } else if (s.type === 'Function' || s.type === 'Unsupported') { rest.push(s); seenFunction = true; }
            else body.push(seenFunction ? withoutPlaces(s) : s);
        });
        if (!body.length) return items;
        return vars.concat([{ type: 'Function', name: 'Class_Initialize', params: [], body: body, loc: undefined }], rest);
    }

    function replaced(n, name, by) {        // the tree with the identifier replaced
        if (Array.isArray(n)) return n.map(function (x) { return replaced(x, name, by); });
        if (!n || typeof n !== 'object') return n;
        if (n.type === 'Identifier' && n.name === name) return by;
        var copy = {};
        for (var k in n) if (has(n, k)) copy[k] = k === 'loc' ? n[k] : replaced(n[k], name, by);
        return copy;
    }
    // VBA: "var __sel1 = x; if (false) {} else if (__sel1 == 1) ..." is Select Case, "var __w1 = x; { ... }" is With
    function plainBlocks(arr) {
        var out = [];
        for (var i = 0; i < arr.length; i++) {
            var s = arr[i], d = s.type === 'VariableDeclaration' && s.declarations.length === 1 ? s.declarations[0] : null;
            if (!d || !/^__(sel|w)\d+$/.test(d.id.name) || !d.init || !arr[i + 1]) { out.push(s); continue; }
            var next = arr[++i], name = d.id.name;
            if (/^__w/.test(name) || next.type !== 'IfStatement') { out.push(replaced(next, name, d.init)); continue; }
            var tests = function (t) {               // __sel1 == 1 || __sel1 == 2
                if (t.type === 'ParenthesizedExpression') return tests(t.expression);
                if (t.type === 'LogicalExpression' && t.operator === '||') { var a = tests(t.left), b = tests(t.right); return a && b ? a.concat(b) : null; }
                return t.type === 'BinaryExpression' && t.operator === '==' && t.left.type === 'Identifier' && t.left.name === name && t.right.type === 'Literal' ? [t.right] : null;
            };
            var cases = [], ok = true, part = next.alternate, items = function (b) { return b.type === 'BlockStatement' ? b.body : [b]; };
            while (part && part.type === 'IfStatement' && ok) {
                var values = tests(part.test), body = items(part.consequent);
                if (!values || breaksOut(body)) { ok = false; break; }
                values.forEach(function (v, k) { cases.push({ type: 'SwitchCase', test: v, consequent: k === values.length - 1 ? body.concat([{ type: 'BreakStatement', label: null, loc: null }]) : [] }); });
                part = part.alternate;
            }
            if (ok && part && breaksOut(items(part))) ok = false;
            if (ok && part) cases.push({ type: 'SwitchCase', test: null, consequent: items(part).concat([{ type: 'BreakStatement', label: null, loc: null }]) });
            if (ok && cases.length) out.push({ type: 'SwitchStatement', discriminant: d.init, cases: cases, loc: { start: s.loc.start, end: next.loc.end } });
            else if (next.alternate) out.push.apply(out, items(replaced(next.alternate, name, d.init)));
        }
        return out;
    }
    function breaksOut(n) {                  // "Exit For" inside a Case leaves the loop, not the switch
        if (Array.isArray(n)) return n.some(breaksOut);
        if (!n || typeof n !== 'object' || /^(For|While|DoWhile|ForIn|Function)/.test(n.type || '')) return false;
        if (n.type === 'BreakStatement') return true;
        for (var k in n) if (k !== 'loc' && has(n, k) && breaksOut(n[k])) return true;
        return false;
    }

    // VBA: On Error GoTo Failed ... Failed: is try { ... } catch (e) { ... }
    function plainOnError(arr) {
        var handlers = {}, some = false;
        arr.forEach(function (s) {
            if (s.type !== 'FunctionDeclaration' || !/^__on_/.test(s.id.name)) return;
            var asks = /"name":"(Number|Source)"/.test(JSON.stringify(s.body));      // Err.Number needs the real object
            handlers[s.id.name] = s.body.body.filter(function (x) { return asks || !(x.type === 'ExpressionStatement' && isCall(x.expression, 'Err.Caught')); });
            some = true;
        });
        if (!some) return arr;
        var jump = function (s) { return s && s.type === 'ReturnStatement' && s.argument && /^__on_/.test(calleeName(s.argument.callee || {}) || '') ? calleeName(s.argument.callee) : ''; };
        var isReturn = function (s) { return !!s && s.type === 'ReturnStatement'; };
        var list = arr.filter(function (s) { return !(s.type === 'FunctionDeclaration' && has(handlers, s.id.name)); }), out = [];
        list.forEach(function (s, i) {
            if (jump(s)) {
                var before = list[i - 1], inner = before && before.type === 'TryStatement' ? before.block.body : [];
                if (!isReturn(before) && !isReturn(inner[inner.length - 1])) out.push.apply(out, handlers[jump(s)].filter(function (x) { return !(x.type === 'ExpressionStatement' && isCall(x.expression, 'Err.Caught')); }));   // runs into the label
                return;
            }
            var name = s.type === 'TryStatement' && s.handler && s.handler.body.body.length === 1 ? jump(s.handler.body.body[0]) : '';
            if (!name) { out.push(s); return; }
            var body = s.block.body, caught = handlers[name].slice(), last = i === list.length - 1 || jump(list[i + 1]);
            var bare = function (x) { return isReturn(x) && !x.argument; };
            if (last && isReturn(body[body.length - 1])) {        // Exit Sub before the label
                if (bare(body[body.length - 1])) body = body.slice(0, -1);
                if (bare(caught[caught.length - 1])) caught.pop();
            } else if (!isReturn(caught[caught.length - 1])) caught.push({ type: 'ReturnStatement', argument: null });
            out.push({ type: 'TryStatement', loc: s.loc, onError: true, block: { type: 'BlockStatement', body: body, loc: s.block.loc }, finalizer: null,
                       handler: { type: 'CatchClause', param: { type: 'Identifier', name: 'e' }, body: { type: 'BlockStatement', body: caught, loc: s.handler.loc } } });
        });
        return out;
    }

    // Statement-level safety: a statement that cannot be raised becomes Unsupported instead of
    // failing the whole function.
    var origList = Raiser.prototype.list;
    Raiser.prototype.list = function (arr) {
        var out = [];
        if (this.lang === 'r') arr = plainTries(arr);
        if (this.lang === 'vba') arr = plainOnError(plainBlocks(arr));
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
