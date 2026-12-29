#include "compiler.h"
#include "parser.tab.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <float.h>
#include <math.h>
#include <stdint.h>

Node *program;
extern int yylex(void);
extern char *yytext;
typedef struct {
    char *data;
    size_t length, capacity;
} Buffer;
typedef struct Symbol {
    char *name, *cname;
    int type, readonly, ready, depth;
    struct Symbol *next;
} Symbol;
typedef struct Function {
    Node *node;
    struct Function *next;
} Function;
typedef struct {
    int type;
    char *code;
} Expression;
static Buffer output = {0};
static Symbol *symbols;
static Function *functions;
static Node *current_function;
static int scope, loops, serial, indent;

void error(int line, const char *format, ...) {
    va_list args;
    fprintf(stderr, "Error line %d: ", line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}
static void *allocate(size_t n) {
    void *p = calloc(n, 1);
    if (!p)
        error(0, "out of memory");
    return p;
}
char *copy(const char *s) {
    char *p = allocate(strlen(s) + 1);
    strcpy(p, s);
    return p;
}
static char *vformat(const char *fmt, va_list args) {
    va_list measure;
    va_copy(measure, args);
    int n = vsnprintf(NULL, 0, fmt, measure);
    va_end(measure);
    if (n < 0)
        error(0, "format failed");
    char *text = allocate((size_t)n + 1);
    vsnprintf(text, (size_t)n + 1, fmt, args);
    return text;
}
static char *format(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char *text = vformat(fmt, args);
    va_end(args);
    return text;
}
static void add(Buffer *b, const char *s) {
    size_t n = strlen(s), capacity = b->capacity ? b->capacity : 256;
    if (n > SIZE_MAX - b->length - 1)
        error(0, "output too large");
    while (capacity < b->length + n + 1) {
        if (capacity > SIZE_MAX / 2)
            error(0, "output too large");
        capacity *= 2;
    }
    if (capacity != b->capacity) {
        char *p = realloc(b->data, capacity);
        if (!p)
            error(0, "out of memory");
        b->data = p;
        b->capacity = capacity;
    }
    memcpy(b->data + b->length, s, n + 1);
    b->length += n;
}
static void emit_c(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char *text = vformat(fmt, args);
    va_end(args);
    for (int i = 0; i < indent; i++)
        add(&output, "    ");
    add(&output, text);
    add(&output, "\n");
    free(text);
}

Node *node(int kind, int line, char *text, Node *a, Node *b, Node *c) {
    Node *n = allocate(sizeof(*n));
    n->kind = kind;
    n->line = line;
    n->text = text;
    n->a = a;
    n->b = b;
    n->c = c;
    return n;
}
Node *chain(Node *head, Node *tail) {
    Node *p = head;
    if (!head)
        return tail;
    while (p->next)
        p = p->next;
    p->next = tail;
    return head;
}

static int is_numeric_type(int type) {
    return type == T_INT || type == T_FLOAT;
}
static int is_scalar_type(int type) {
    return is_numeric_type(type) || type == T_STRING || type == T_BOOL;
}
static const char *operator_code(int op) {
    switch (op) {
    case OP_EQ: return "OP_EQ";
    case OP_NE: return "OP_NE";
    case OP_LE: return "OP_LE";
    case OP_GE: return "OP_GE";
    default: return format("'%c'", op);
    }
}
static const char *type_name(int type) {
    if (type == T_INT)
        return "int";
    if (type == T_FLOAT)
        return "float";
    if (type == T_BOOL)
        return "bool";
    if (type == T_STRING)
        return "string";
    if (type == T_EMPTY)
        return "empty list";
    if (BASE(type) == T_LIST)
        return format("list<%s>", type_name(ELEM(type)));
    if (BASE(type) == T_ARRAY)
        return format("array<%s>", type_name(ELEM(type)));
    return "unknown type";
}
static void check_assignment_type(int expected, int actual, int line) {
    if (expected == actual || (expected == T_FLOAT && actual == T_INT) ||
        (BASE(expected) == T_LIST && actual == T_EMPTY))
        return;
    error(line, "incompatible types (expected %s, got %s)", type_name(expected), type_name(actual));
}
static Symbol *lookup(const char *name, int line) {
    Symbol *s;
    for (s = symbols; s; s = s->next)
        if (!strcmp(s->name, name)) {
            if (!s->ready)
                error(line, "variable '%s' is used in its own initializer", name);
            return s;
        }
    error(line, "undeclared variable '%s'", name);
    return NULL;
}
static Symbol *declare(Node *n, int type, int readonly) {
    Symbol *s;
    for (s = symbols; s && s->depth == scope; s = s->next)
        if (!strcmp(s->name, n->text))
            error(n->line, "duplicate variable '%s'", n->text);
    s = allocate(sizeof(*s));
    s->name = n->text;
    s->type = type;
    s->readonly = readonly;
    s->depth = scope;
    s->cname = format("u_%d_%s", serial++, n->text);
    s->next = symbols;
    symbols = s;
    return s;
}
static void leave(void) {
    while (symbols && symbols->depth == scope) {
        Symbol *old = symbols;
        symbols = old->next;
        free(old->cname);
        free(old);
    }
    scope--;
}
static Function *find_function(const char *name) {
    Function *f;
    for (f = functions; f; f = f->next)
        if (!strcmp(f->node->text, name))
            return f;
    return NULL;
}
static Node *find_machine(const char *name) {
    for (Node *n = program; n; n = n->next)
        if (n->kind == N_MACHINE && !strcmp(n->text, name))
            return n;
    return NULL;
}

static Node *require_machine(Node *use) {
    Node *machine = find_machine(use->text);
    if (!machine)
        error(use->line, "unknown machine '%s'", use->text);
    return machine;
}

static Node *find_state(Node *machine, const char *name) {
    for (Node *state = machine->as.machine.states; state; state = state->next)
        if (!strcmp(state->text, name))
            return state;
    return NULL;
}

static Node *require_state(Node *machine, Node *label) {
    Node *state = find_state(machine, label->text);
    if (!state)
        error(label->line, "unknown state '%s' in machine '%s'", label->text, machine->text);
    return state;
}

static void require_event(Node *machine, Node *event) {
    for (Node *state = machine->as.machine.states; state; state = state->next)
        for (Node *edge = state->as.state.transitions; edge; edge = edge->next)
            if (!strcmp(edge->as.transition.event->text, event->text))
                return;
    error(event->line, "unknown event '%s' in machine '%s'", event->text, machine->text);
}

static void compile_transition(Node *machine, Node *state, Node *edge) {
    Node *followup = edge->as.transition.followup;
    char *receiver = "NULL", *message = "NULL";
    if (followup) {
        Node *destination = require_machine(followup);
        require_event(destination, followup->a);
        receiver = format("&sm_%s", destination->text);
        message = format("\"%s\"", followup->a->text);
    }
    Node *target = require_state(machine, edge->as.transition.target);
    emit_c("{%d, \"%s\", %d, %s, %s},", state->as.state.id,
         edge->as.transition.event->text, target->as.state.id, receiver, message);
}

static void compile_machine(Node *machine) {
    const char *name = machine->text;
    Node *states = machine->as.machine.states;
    if (find_machine(name) != machine)
        error(machine->line, "duplicate machine '%s'", name);

    int state_count = 0;
    size_t edge_count = 0;
    for (Node *state = states; state; state = state->next) {
        if (find_state(machine, state->text) != state)
            error(state->line, "duplicate state '%s' in machine '%s'", state->text, name);
        state->as.state.id = state_count++;
        for (Node *edge = state->as.state.transitions; edge; edge = edge->next) {
            const char *event = edge->as.transition.event->text;
            edge_count++;
            for (Node *prior = state->as.state.transitions; prior != edge; prior = prior->next)
                if (!strcmp(prior->as.transition.event->text, event))
                    error(edge->line, "duplicate transition from '%s' on '%s' in machine '%s'",
                          state->text, event, name);
        }
    }

    int initial = require_state(machine, machine->as.machine.initial_state)->as.state.id;
    emit_c("static const MachineState states_%s[] = {", name);
    indent++;
    for (Node *state = states; state; state = state->next)
        emit_c("{\"%s\", %d},", state->text, state->as.state.terminal);
    indent--;
    emit_c("};");

    if (edge_count) {
        emit_c("static const MachineEdge edges_%s[] = {", name);
        indent++;
        for (Node *state = states; state; state = state->next)
            for (Node *edge = state->as.state.transitions; edge; edge = edge->next)
                compile_transition(machine, state, edge);
        indent--;
        emit_c("};");
    }
    emit_c("static Machine sm_%s = {\"%s\", %d, %d, %d, states_%s, %s, %zu};",
         name, name, initial, initial, state_count, name,
         edge_count ? format("edges_%s", name) : "NULL", edge_count);
}

static int builtin_arity(const char *name) {
    static const struct {
        const char *name;
        int arity;
    } builtins[] = {
        {"int", 1}, {"float", 1}, {"bool", 1},
        {"len", 1}, {"append", 2}, {"insert", 3}, {"remove", 2}, {"pop", 1},
        {"abs", 1}, {"sqrt", 1}, {"min", 2}, {"max", 2},
        {"slice", 3}, {"reverse", 1},
    };
    for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
        if (!strcmp(name, builtins[i].name))
            return builtins[i].arity;
    return 0;
}
static Expression compile_expression(Node *n);

static char *compile_event(Node *event) {
    Expression value = compile_expression(event);
    if (value.type != T_STRING)
        error(event->line, "machine event must be string");
    return value.code;
}
static Expression result(int type, char *code) {
    Expression e;
    e.type = type;
    e.code = code;
    return e;
}
static char *cast(Expression e, int type, int line) {
    check_assignment_type(type, e.type, line);
    if (e.type == type)
        return e.code;
    return format("v_cast(%s, %d, %d)", e.code, type, line);
}
static void require_numeric(Expression e, int line) {
    if (!is_numeric_type(e.type))
        error(line, "expected a number");
}
static void require_truth_value(Expression value, int line) {
    if (value.type != T_BOOL && !is_numeric_type(value.type))
        error(line, "condition expects bool or a number");
}

static int is_simple(Node *n) {
    return n->kind == N_NAME || n->kind == N_INT || n->kind == N_FLOAT ||
           n->kind == N_BOOL || n->kind == N_STRING;
}

static char *save_value(Buffer *order, Node *n, char *code) {
    if (is_simple(n))
        return code;
    char *name = format("temp_%d", serial++);
    emit_c("Value %s;", name);
    add(order, format("%s = %s, ", name, code));
    return name;
}

static char *ordered(Buffer *order, char *code) {
    return order->length ? format("(%s%s)", order->data, code) : code;
}

static char *compile_arguments(Buffer *order, Node *arguments, Node *parameters, const char *name, int line) {
    Node *argument = arguments, *parameter = parameters;
    Buffer code = {0};
    while (argument && parameter) {
        Expression value = compile_expression(argument);
        if (code.length)
            add(&code, ", ");
        char *converted = cast(value, parameter->type, line);
        add(&code, argument->next ? save_value(order, argument, converted) : converted);
        argument = argument->next;
        parameter = parameter->next;
    }
    if (parameter)
        error(line, "not enough arguments for '%s'", name);
    if (argument)
        error(line, "too many arguments for '%s'", name);
    return code.data ? code.data : copy("");
}

static Expression compile_builtin_call(const char *name, Expression *args, int count, int wanted, int line) {
    if (count != wanted)
        error(line, "'%s' expects %d arguments", name, wanted);
    if (!strcmp(name, "slice")) {
        int kind = BASE(args[0].type);
        if (kind != T_STRING && kind != T_ARRAY && kind != T_LIST && kind != T_EMPTY)
            error(line, "slice expects a string, array or list");
        if (args[1].type != T_INT || args[2].type != T_INT)
            error(line, "slice start and count must be int");
        return result(
            kind == T_STRING  ? T_STRING
            : kind == T_EMPTY ? T_EMPTY
                              : CONTAINER(T_LIST, ELEM(args[0].type)),
            format("v_slice(%s, %s, %s, %d)", args[0].code, args[1].code, args[2].code, line));
    }
    if (!strcmp(name, "reverse")) {
        int kind = BASE(args[0].type);
        if (kind != T_ARRAY && kind != T_LIST && kind != T_EMPTY)
            error(line, "%s expects an array or list", name);
        return result(args[0].type, format("v_reverse(%s)", args[0].code));
    }
    if (!strcmp(name, "bool") || !strcmp(name, "int") || !strcmp(name, "float")) {
        int target = !strcmp(name, "bool") ? T_BOOL : !strcmp(name, "int") ? T_INT : T_FLOAT;
        if (args[0].type == target)
            return args[0];
        if (args[0].type != T_BOOL)
            require_numeric(args[0], line);
        return result(target, format("v_cast(%s, %d, %d)", args[0].code, target, line));
    }
    if (!strcmp(name, "abs") || !strcmp(name, "sqrt")) {
        require_numeric(args[0], line);
        return result(!strcmp(name, "sqrt") ? T_FLOAT : args[0].type,
                      format("v_%s(%s, %d)", name, args[0].code, line));
    }
    if (!strcmp(name, "min") || !strcmp(name, "max")) {
        require_numeric(args[0], line);
        require_numeric(args[1], line);
        return result(numeric_type(args[0].type, args[1].type),
                      format("v_minmax(%s, %s, %d, %d)",
                             args[0].code,
                             args[1].code,
                             !strcmp(name, "max"),
                             line));
    }
    if (!strcmp(name, "len")) {
        int type = BASE(args[0].type);
        if (type != T_LIST && type != T_ARRAY && type != T_STRING && type != T_EMPTY)
            error(line, "len expects a string, array or list");
        return result(T_INT, format("v_len(%s, %d)", args[0].code, line));
    }
    if (BASE(args[0].type) != T_LIST)
        error(line, "'%s' expects a typed list", name);
    int element = ELEM(args[0].type);
    char *list = args[0].code;
    if (!strcmp(name, "pop"))
        return result(element, format("v_pop(%s, %d)", list, line));
    if (!strcmp(name, "append")) {
        check_assignment_type(element, args[1].type, line);
        return result(T_INT, format("v_append(%s, %s, %d)", list, args[1].code, line));
    }
    if (args[1].type != T_INT)
        error(line, "index must be int");
    char *index = args[1].code;
    if (!strcmp(name, "remove"))
        return result(element, format("v_remove(%s, %s, %d)", list, index, line));
    check_assignment_type(element, args[2].type, line);
    return result(T_INT, format("v_insert(%s, %s, %s, %d)", list, index, args[2].code, line));
}
static Expression compile_call(Node *n) {
    const char *name = n->text;
    Buffer order = {0};
    int arity = builtin_arity(name);
    if (arity) {
        Expression arguments[arity];
        int count = 0;
        for (Node *arg = n->a; arg; arg = arg->next) {
            if (count == arity)
                error(n->line, "'%s' expects %d arguments", name, arity);
            Expression value = compile_expression(arg);
            if (arg->next)
                value.code = save_value(&order, arg, value.code);
            arguments[count++] = value;
        }
        Expression call = compile_builtin_call(name, arguments, count, arity, n->line);
        call.code = ordered(&order, call.code);
        return call;
    }
    Function *function = find_function(name);
    if (!function)
        error(n->line, "unknown function '%s'", name);
    char *arguments = compile_arguments(&order, n->a, function->node->a, name, n->line);
    return result(function->node->type, ordered(&order, format("fn_%s(%s)", name, arguments)));
}

static char *c_string_literal(const char *text) {
    size_t length = strlen(text);
    if (length > (SIZE_MAX - 1) / 2)
        error(0, "string literal too large");
    char *escaped = allocate(2 * length + 1);
    char *out = escaped;
    for (; *text; text++) {
        if (*text == '?')
            *out++ = '\\';
        *out++ = *text;
    }
    *out = '\0';
    return escaped;
}

static Expression compile_list(Node *n) {
    enum { MAX_LITERAL = 1024 };
    Buffer order = {0}, data = {0};
    int count = 0, element = 0;
    for (Node *p = n->a; p; p = p->next) {
        if (count == MAX_LITERAL)
            error(n->line, "list literal too long");
        Expression item = compile_expression(p);
        if (!is_scalar_type(item.type))
            error(n->line, "nested containers are not supported");
        if (!element)
            element = item.type;
        else if (is_numeric_type(element) && is_numeric_type(item.type))
            element = numeric_type(element, item.type);
        else if (element != item.type)
            error(n->line, "list elements have incompatible types");
        if (count)
            add(&data, ", ");
        add(&data, p->next ? save_value(&order, p, item.code) : item.code);
        count++;
    }
    int type = count ? CONTAINER(T_LIST, element) : T_EMPTY;
    char *items = count ? format("(Value[]){%s}", data.data) : "NULL";
    char *code = format("v_list(%d, %d, %s, %d)", type, count, items, n->line);
    return result(type, ordered(&order, code));
}

static Expression compile_binary(Expression a, int op, Expression b, int line) {
    int type;
    if (a.type == T_BOOL || b.type == T_BOOL) {
        if (a.type != b.type || (op != OP_EQ && op != OP_NE))
            error(line, "bool supports only is and != with bool");
        type = T_BOOL;
    } else if (a.type == T_STRING && b.type == T_STRING) {
        if (op != '+' && !is_comparison_operator(op))
            error(line, "invalid string operation");
        type = op == '+' ? T_STRING : T_BOOL;
    } else {
        require_numeric(a, line);
        require_numeric(b, line);
        if (op == '%' && (a.type != T_INT || b.type != T_INT))
            error(line, "remainder requires int");
        type = is_comparison_operator(op) ? T_BOOL : numeric_type(a.type, b.type);
    }
    char *code = format("v_binary(%s, %s, %s, %d)", a.code, operator_code(op), b.code, line);
    return result(type, code);
}

static Expression compile_expression(Node *n) {
    Expression a, b;
    Buffer order = {0};
    Symbol *s;
    int op;
    if (n->kind == N_BOOL)
        return result(T_BOOL, format("v_bool(%d)", !strcmp(n->text, "true")));
    if (n->kind == N_INT) {
        long long v;
        errno = 0;
        v = strtoll(n->text, NULL, 10);
        if (errno == ERANGE || v > INT_MAX)
            error(n->line, "integer literal out of range");
        return result(T_INT, format("v_int(%lld)", v));
    }
    if (n->kind == N_FLOAT) {
        double value;
        float f;
        errno = 0;
        value = strtod(n->text, NULL);
        if (errno == ERANGE || !isfinite(value) || fabs(value) > FLT_MAX)
            error(n->line, "float literal out of range");
        f = (float)value;
        if (value != 0 && f == 0)
            error(n->line, "float literal underflow");
        return result(T_FLOAT, format("v_float((float)%.17g)", value));
    }
    if (n->kind == N_STRING)
        return result(T_STRING, format("v_string(%s)", c_string_literal(n->text)));
    if (n->kind == N_NAME) {
        s = lookup(n->text, n->line);
        return result(s->type, copy(s->cname));
    }
    if (n->kind == N_MACHINE_CAN) {
        const char *name = require_machine(n)->text;
        return result(T_BOOL,
                      format("v_bool(machine_can(&sm_%s, (%s).as.s))",
                             name, compile_event(n->a)));
    }
    if (n->kind == N_MACHINE_ALLOWED || n->kind == N_MACHINE_VERIFY) {
        const char *name = require_machine(n)->text;
        if (n->kind == N_MACHINE_ALLOWED)
            return result(CONTAINER(T_LIST, T_STRING),
                          format("machine_allowed(&sm_%s, %d)", name, n->line));
        return result(T_BOOL, format("machine_verify(&sm_%s, %d)", name, n->line));
    }
    if (n->kind == N_MACHINE_STATE) {
        const char *name = require_machine(n)->text;
        return result(T_STRING, format("v_string(sm_%s.states[sm_%s.state].name)", name, name));
    }
    if (n->kind == N_CALL)
        return compile_call(n);
    if (n->kind == N_LIST)
        return compile_list(n);
    if (n->kind == N_INDEX) {
        a = compile_expression(n->a);
        b = compile_expression(n->b);
        if (b.type != T_INT)
            error(n->line, "index must be int");
        if (BASE(a.type) != T_LIST && BASE(a.type) != T_ARRAY && a.type != T_STRING)
            error(n->line, "indexing requires a container or string");
        char *source = save_value(&order, n->a, a.code);
        return result(a.type == T_STRING ? T_STRING : ELEM(a.type),
                      ordered(&order, format("v_get(%s, %s, %d)", source, b.code, n->line)));
    }
    if (n->kind == N_UNARY) {
        if (n->text[0] == '-' && n->a->kind == N_INT &&
            strtoll(n->a->text, NULL, 10) == (long long)INT_MAX + 1)
            return result(T_INT, copy("v_int((-2147483647 - 1))"));
        a = compile_expression(n->a);
        if (!strcmp(n->text, "not")) {
            require_truth_value(a, n->line);
            return result(T_BOOL, format("v_bool(!v_truth(%s))", a.code));
        }
        require_numeric(a, n->line);
        return result(a.type, format("v_neg(%s, %d)", a.code, n->line));
    }
    if (n->kind != N_BINARY)
        error(n->line, "invalid expression");
    a = compile_expression(n->a);
    b = compile_expression(n->b);
    if (!strcmp(n->text, "and") || !strcmp(n->text, "or")) {
        require_truth_value(a, n->line);
        require_truth_value(b, n->line);
        return result(T_BOOL,
                      format("v_bool(v_truth(%s) %s v_truth(%s))", a.code,
                             n->text[0] == 'a' ? "&&" : "||", b.code));
    }
    op = !strcmp(n->text, "is")   ? OP_EQ
         : !strcmp(n->text, "!=") ? OP_NE
         : !strcmp(n->text, "<=") ? OP_LE
         : !strcmp(n->text, ">=") ? OP_GE
                                  : n->text[0];
    a.code = save_value(&order, n->a, a.code);
    Expression value = compile_binary(a, op, b, n->line);
    return result(value.type, ordered(&order, value.code));
}

typedef struct {
    int type;
    char *variable, *container, *index;
} AssignmentTarget;

static AssignmentTarget compile_assignment_target(Node *n, int line, Buffer *order) {
    if (n->kind == N_NAME) {
        Symbol *symbol = lookup(n->text, n->line);
        if (symbol->readonly)
            error(line, "cannot change constant");
        return (AssignmentTarget){.type = symbol->type, .variable = symbol->cname};
    }
    if (n->kind != N_INDEX)
        error(n->line, "assignment target must be a variable or element");
    Expression container = compile_expression(n->a);
    Expression index = compile_expression(n->b);
    if (BASE(container.type) != T_ARRAY && BASE(container.type) != T_LIST)
        error(n->line, "only arrays and lists support indexed assignment");
    if (index.type != T_INT)
        error(n->line, "index must be int");
    char *source = save_value(order, n->a, container.code);
    char *position = save_value(order, n->b, index.code);
    return (AssignmentTarget){.type = ELEM(container.type), .container = source, .index = position};
}

static char *compile_assignment(Node *n) {
    Buffer order = {0};
    AssignmentTarget target = compile_assignment_target(n->a, n->line, &order);
    Expression value = compile_expression(n->b);
    int op = n->text[0];
    if (op != '=') {
        char *left = target.variable;
        if (!left) {
            left = format("v_get(%s, %s, %d)", target.container, target.index, n->line);
            if (!is_simple(n->b))
                left = save_value(&order, n->a, left);
        }
        value = compile_binary(result(target.type, left), op, value, n->line);
    }
    if (target.variable)
        return format("%s = %s", target.variable, cast(value, target.type, n->line));
    check_assignment_type(target.type, value.type, n->line);
    char *set = format("v_set(%s, %s, %s, %d)", target.container, target.index, value.code, n->line);
    return ordered(&order, set);
}
static char *compile_declaration(Node *n) {
    Symbol *s = declare(n, n->kind == N_ARRAY ? CONTAINER(T_ARRAY, n->type) : n->type, n->flag);
    Expression e = compile_expression(n->a);
    char *text;
    if (n->kind == N_ARRAY) {
        if (!is_scalar_type(n->type))
            error(n->line, "array element must be int, float, string or bool");
        if (e.type != T_INT)
            error(n->line, "array size must be int");
        text = format("Value %s = v_array(%d, %s, %d)", s->cname, n->type, e.code, n->line);
    } else {
        if (!s->type) {
            if (e.type == T_EMPTY)
                error(n->line, "empty list requires an explicit type");
            s->type = e.type;
        }
        text = format("Value %s = %s", s->cname, cast(e, s->type, n->line));
    }
    s->ready = 1;
    return text;
}
static void compile_statement(Node *n);
static char *compile_condition(Node *n) {
    Expression e = compile_expression(n);
    require_truth_value(e, n->line);
    return format("v_truth(%s)", e.code);
}
static void block(Node *n) {
    Node *p;
    emit_c("{");
    indent++;
    scope++;
    for (p = n->a; p; p = p->next)
        compile_statement(p);
    leave();
    indent--;
    emit_c("}");
}
static void compile_statement(Node *n) {
    Node *p;
    Expression a;
    switch (n->kind) {
    case N_BLOCK:
        block(n);
        break;
    case N_DECL:
    case N_ARRAY:
        emit_c("%s;", compile_declaration(n));
        break;
    case N_ASSIGN:
        emit_c("%s;", compile_assignment(n));
        break;
    case N_EXPR:
        a = compile_expression(n->a);
        emit_c("(void)(%s);", a.code);
        break;
    case N_INPUT: {
        Buffer order = {0};
        AssignmentTarget target = compile_assignment_target(n->a, n->line, &order);
        if (!is_scalar_type(target.type))
            error(n->line, "input expects a scalar variable or element");
        char *value = format("v_input(%d, %d)", target.type, n->line);
        if (target.variable)
            emit_c("%s = %s;", target.variable, value);
        else {
            char *set = format("v_set(%s, %s, %s, %d)", target.container, target.index, value, n->line);
            emit_c("(void)%s;", ordered(&order, set));
        }
        break;
    }
    case N_EMIT: {
        Node *machine = require_machine(n);
        char *event;
        if (n->flag) {
            event = format("(%s).as.s", compile_event(n->a));
        } else {
            require_event(machine, n->a);
            event = format("\"%s\"", n->a->text);
        }
        emit_c("machine_emit(&sm_%s, %s, %d);", machine->text, event, n->line);
        break;
    }
    case N_MACHINE_GRAPH:
        emit_c("machine_graph(&sm_%s);", require_machine(n)->text);
        break;
    case N_SETSTATE:
    case N_RESET: {
        Node *machine = require_machine(n);
        Node *label = n->kind == N_RESET ? machine->as.machine.initial_state : n->a;
        int target = require_state(machine, label)->as.state.id;
        emit_c("sm_%s.state = %d;", machine->text, target);
        break;
    }
    case N_PRINT:
        for (p = n->a; p; p = p->next) {
            a = compile_expression(p);
            emit_c("v_print(%s);", a.code);
        }
        emit_c("putchar('\\n');");
        break;
    case N_IF:
        emit_c("if (%s)", compile_condition(n->a));
        block(n->b);
        if (n->c) {
            emit_c("else {");
            indent++;
            compile_statement(n->c);
            indent--;
            emit_c("}");
        }
        break;
    case N_WHILE:
        emit_c("while (%s)", compile_condition(n->a));
        loops++;
        block(n->b);
        loops--;
        break;
    case N_DO: {
        char *condition = compile_condition(n->b);
        emit_c("do");
        loops++;
        block(n->a);
        loops--;
        emit_c("while (%s);", condition);
        break;
    }
    case N_FOR: {
        ForLoop loop = n->as.for_loop;
        emit_c("{");
        indent++;
        scope++;
        if (loop.init)
            emit_c("%s;", loop.init->kind == N_ASSIGN ? compile_assignment(loop.init)
                                                  : compile_declaration(loop.init));
        char *condition = compile_condition(loop.condition);
        char *step = loop.step ? compile_assignment(loop.step) : "";
        emit_c("for (; %s; %s)", condition, step);
        loops++;
        block(loop.body);
        loops--;
        leave();
        indent--;
        emit_c("}");
        break;
    }
    case N_FOREACH: {
        Expression source = compile_expression(n->a);
        int kind = BASE(source.type), id = serial++;
        Symbol *element;
        if (kind != T_ARRAY && kind != T_LIST && kind != T_STRING)
            error(n->line, "foreach expects a typed list, array or string");
        emit_c("{");
        indent++;
        scope++;
        emit_c("Value each_%d = v_snapshot(%s, %d);", id, source.code, n->line);
        if (kind == T_STRING)
            emit_c("const char *cursor_%d = each_%d.as.s;", id, id);
        else
            emit_c("int count_%d = v_len(each_%d, %d).as.i;", id, id, n->line);
        element = declare(n, kind == T_STRING ? T_STRING : ELEM(source.type), 0);
        element->ready = 1;
        if (kind == T_STRING)
            emit_c("while (*cursor_%d) {", id);
        else
            emit_c("for (int index_%d = 0; index_%d < count_%d; index_%d++) {", id, id, id, id);
        indent++;
        if (kind == T_STRING)
            emit_c("Value %s = v_next_char(&cursor_%d, %d);", element->cname, id, n->line);
        else
            emit_c("Value %s = v_get(each_%d, v_int(index_%d), %d);", element->cname, id, id, n->line);
        loops++;
        block(n->b);
        loops--;
        indent--;
        emit_c("}");
        leave();
        indent--;
        emit_c("}");
        break;
    }
    case N_BREAK:
    case N_CONTINUE:
        if (!loops)
            error(n->line, "loop control outside a loop");
        emit_c("%s;", n->kind == N_BREAK ? "break" : "continue");
        break;
    case N_RETURN:
        if (!current_function)
            error(n->line, "return outside a function");
        a = compile_expression(n->a);
        emit_c("return %s;", cast(a, current_function->type, n->line));
        break;
    default:
        error(n->line, "invalid statement");
    }
}

static char *signature(Node *f, int bind) {
    Node *p;
    Buffer b = {0};
    int i = 0;
    for (p = f->a; p; p = p->next) {
        if (i++)
            add(&b, ", ");
        if (bind) {
            Symbol *s = declare(p, p->type, 0);
            s->ready = 1;
            add(&b, format("Value %s", s->cname));
        } else
            add(&b, "Value");
    }
    return b.data ? b.data : copy("void");
}
void compile_program(Node *root) {
    Node *n;
    Function *f;
    for (n = root; n; n = n->next)
        if (n->kind == N_FUNC) {
            if (builtin_arity(n->text) || find_function(n->text))
                error(n->line, "duplicate or reserved function '%s'", n->text);
            f = allocate(sizeof(*f));
            f->node = n;
            f->next = functions;
            functions = f;
        }
    emit_c("#include \"runtime.h\"");
    emit_c("#include <stdio.h>");
    emit_c("");
    for (n = root; n; n = n->next)
        if (n->kind == N_MACHINE)
            emit_c("static Machine sm_%s;", n->text);
    for (n = root; n; n = n->next)
        if (n->kind == N_MACHINE)
            compile_machine(n);
    for (n = root; n; n = n->next)
        if (n->kind == N_FUNC)
            emit_c("static Value fn_%s(%s);", n->text, signature(n, 0));
    for (n = root; n; n = n->next)
        if (n->kind == N_FUNC) {
            current_function = n;
            scope++;
            emit_c("static Value fn_%s(%s)", n->text, signature(n, 1));
            emit_c("{");
            indent++;
            scope++;
            {
                Node *s;
                for (s = n->b->a; s; s = s->next)
                    compile_statement(s);
            }
            emit_c("return v_zero(%d, %d);", n->type, n->line);
            leave();
            indent--;
            emit_c("}");
            leave();
            current_function = NULL;
        }
    emit_c("int main(void)");
    emit_c("{");
    indent++;
    scope++;
    emit_c("rt_init();");
    for (n = root; n; n = n->next)
        if (n->kind == N_MACHINE)
            emit_c("(void)&sm_%s;", n->text);
        else if (n->kind != N_FUNC)
            compile_statement(n);
    emit_c("return 0;");
    leave();
    indent--;
    emit_c("}");
    fputs(output.data, stdout);
}

#define TOKEN_NAME(token) {token, #token}
static const char *token_name(int token) {
    static const struct {
        int token;
        const char *name;
    } names[] = {
        TOKEN_NAME(IDENTIFIER), TOKEN_NAME(INTEGER), TOKEN_NAME(BOOLEAN),
        TOKEN_NAME(REAL), TOKEN_NAME(STRING), TOKEN_NAME(TYPE),
        TOKEN_NAME(LIST), TOKEN_NAME(ARRAY), TOKEN_NAME(VAR),
        TOKEN_NAME(CONST), TOKEN_NAME(INPUT), TOKEN_NAME(PRINT),
        TOKEN_NAME(IF), TOKEN_NAME(ELSE), TOKEN_NAME(WHILE),
        TOKEN_NAME(FOR), TOKEN_NAME(FOREACH), TOKEN_NAME(DO),
        TOKEN_NAME(BREAK), TOKEN_NAME(CONTINUE), TOKEN_NAME(FUNC),
        TOKEN_NAME(RETURN), TOKEN_NAME(MACHINE), TOKEN_NAME(START),
        TOKEN_NAME(STATE), TOKEN_NAME(ON), TOKEN_NAME(EMIT),
        TOKEN_NAME(TO), TOKEN_NAME(ALLOWED), TOKEN_NAME(GRAPH),
        TOKEN_NAME(VERIFY), TOKEN_NAME(NOT), TOKEN_NAME(SETSTATE),
        TOKEN_NAME(RESET), TOKEN_NAME(CAN), TOKEN_NAME(ARROW),
        TOKEN_NAME(UPDATE),
        {EQ, "COMPARISON"}, {NE, "COMPARISON"},
        {LE, "COMPARISON"}, {GE, "COMPARISON"},
        {AND, "LOGIC"}, {OR, "LOGIC"}, {INCREMENT, "UPDATE"},
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (names[i].token == token)
            return names[i].name;
    return "SYMBOL";
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--tokens")) {
        int t;
        while ((t = yylex()))
            printf("%s %s\n", token_name(t), yytext);
        return 0;
    }
    if (argc != 1) {
        fputs("Usage: translator [--tokens] < program.src\n", stderr);
        return 1;
    }
    if (yyparse())
        return 1;
    compile_program(program);
    return 0;
}
