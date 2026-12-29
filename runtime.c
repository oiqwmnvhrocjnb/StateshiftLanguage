#include "runtime.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <float.h>
#include <errno.h>
#include <math.h>
#include <ctype.h>

#define MAX_ELEMENTS 1000000
#define MAX_TRANSITIONS 1024

static int checked_int(long long value, int line) {
    if (value < INT_MIN || value > INT_MAX)
        rt_error(line, "integer overflow");
    return (int)value;
}

static float checked_float(double value, int line) {
    float result;
    if (!isfinite(value) || value > FLT_MAX || value < -FLT_MAX)
        rt_error(line, "float overflow");
    result = (float)value;
    if (value != 0.0 && result == 0.0f)
        rt_error(line, "float underflow");
    return result;
}

static int lang_i_binary(int a, int op, int b, int line) {
    switch (op) {
    case '+':
        return checked_int((long long)a + b, line);
    case '-':
        return checked_int((long long)a - b, line);
    case '*':
        return checked_int((long long)a * b, line);
    case '/':
        if (b == 0)
            rt_error(line, "division by zero");
        return checked_int((long long)a / b, line);
    case '%':
        if (b == 0)
            rt_error(line, "remainder by zero");
        return (int)((long long)a % b);
    default:
        rt_error(line, "invalid integer operation");
        return 0;
    }
}
static int lang_i_neg(int value, int line) {
    return checked_int(-(long long)value, line);
}
static float lang_f_binary(float a, int op, float b, int line) {
    switch (op) {
    case '+':
        return checked_float((double)a + b, line);
    case '-':
        return checked_float((double)a - b, line);
    case '*':
        return checked_float((double)a * b, line);
    case '/':
        if (b == 0.0f)
            rt_error(line, "division by zero");
        return checked_float((double)a / b, line);
    default:
        rt_error(line, "invalid float operation");
        return 0.0f;
    }
}
static int lang_to_int(float value, int line) {
    if (!isfinite(value) || (double)value < INT_MIN || (double)value > INT_MAX)
        rt_error(line, "float is outside the int range");
    return (int)value;
}

static void read_line(char *buffer, size_t size, int line, const char *message) {
    if (!fgets(buffer, (int)size, stdin))
        rt_error(line, message);
    size_t n = strlen(buffer);
    if (n && buffer[n - 1] == '\n')
        buffer[--n] = 0;
    else if (!feof(stdin))
        rt_error(line, "input line is too long");
    if (n && buffer[n - 1] == '\r')
        buffer[n - 1] = 0;
}

static int only_space(const char *s) {
    while (*s && isspace((unsigned char)*s))
        s++;
    return *s == '\0';
}

static int lang_read_int(int line) {
    char buffer[256], *end;
    long value;
    read_line(buffer, sizeof(buffer), line, "expected one number on a line");
    errno = 0;
    value = strtol(buffer, &end, 10);
    if (end == buffer || !only_space(end))
        rt_error(line, "invalid integer input");
    if (errno == ERANGE || value < INT_MIN || value > INT_MAX)
        rt_error(line, "integer input is out of range");
    return (int)value;
}

static float lang_read_float(int line) {
    char buffer[256], *end;
    double value;
    read_line(buffer, sizeof(buffer), line, "expected one number on a line");
    errno = 0;
    value = strtod(buffer, &end);
    if (end == buffer || !only_space(end) || strchr(buffer, 'x') || strchr(buffer, 'X'))
        rt_error(line, "invalid decimal float input");
    if (errno == ERANGE || !isfinite(value))
        rt_error(line, "float input is out of range");
    return checked_float(value, line);
}

typedef struct Allocation {
    void *pointer;
    struct Allocation *next;
} Allocation;
static Allocation *allocations;
void rt_error(int line, const char *format, ...) {
    va_list args;
    fflush(stdout);
    fprintf(stderr, "Runtime error line %d: ", line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    exit(1);
}
static const MachineEdge *machine_find_edge(const Machine *machine, const char *event) {
    for (size_t i = 0; i < machine->count; i++) {
        const MachineEdge *edge = &machine->edges[i];
        if (edge->from == machine->state && !strcmp(edge->event, event))
            return edge;
    }
    return NULL;
}

int machine_can(const Machine *machine, const char *event) {
    return machine_find_edge(machine, event) != NULL;
}

void machine_emit(Machine *machine, const char *event, int line) {
    for (int step = 0; step < MAX_TRANSITIONS; step++) {
        const MachineEdge *edge = machine_find_edge(machine, event);
        if (!edge)
            rt_error(line, "machine '%s' in state '%s' cannot handle '%s'",
                     machine->name, machine->states[machine->state].name, event);
        machine->state = edge->to;
        if (!edge->receiver)
            return;
        machine = edge->receiver;
        event = edge->message;
    }
    rt_error(line, "machine event chain exceeds %d transitions", MAX_TRANSITIONS);
}

void machine_graph(const Machine *machine) {
    printf("Machine %s (start: %s)\n", machine->name, machine->states[machine->initial].name);
    for (int i = 0; i < machine->state_count; i++)
        printf("  State %s%s\n", machine->states[i].name,
               machine->states[i].terminal ? " (final)" : "");
    for (size_t i = 0; i < machine->count; i++) {
        const MachineEdge *edge = &machine->edges[i];
        printf("  %s | %s -> %s", machine->states[edge->from].name,
               edge->event, machine->states[edge->to].name);
        if (edge->receiver)
            printf(" | emit %s to %s", edge->message, edge->receiver->name);
        putchar('\n');
    }
}

Value machine_verify(const Machine *machine, int line) {
    int count = machine->state_count, end = 0, ok = 1;
    int *queue = calloc((size_t)count, sizeof(*queue));
    unsigned char *seen = calloc((size_t)count, sizeof(*seen));
    if (!queue || !seen) {
        free(queue);
        free(seen);
        rt_error(line, "out of memory during machine verification");
    }
    queue[end++] = machine->initial;
    seen[machine->initial] = 1;
    for (int head = 0; head < end; head++) {
        int state = queue[head];
        int outgoing = 0;
        for (size_t i = 0; i < machine->count; i++) {
            const MachineEdge *edge = &machine->edges[i];
            if (edge->from != state)
                continue;
            outgoing = 1;
            if (!seen[edge->to]) {
                seen[edge->to] = 1;
                queue[end++] = edge->to;
            }
        }
        if (!outgoing && !machine->states[state].terminal) {
            printf("Verify %s: dead end at %s\n", machine->name, machine->states[state].name);
            ok = 0;
        }
    }
    for (int i = 0; i < count; i++) {
        if (!seen[i]) {
            printf("Verify %s: unreachable state %s\n", machine->name, machine->states[i].name);
            ok = 0;
        }
    }
    free(queue);
    free(seen);
    return v_bool(ok);
}

Value machine_allowed(const Machine *machine, int line) {
    int count = 0;
    for (size_t i = 0; i < machine->count; i++)
        if (machine->edges[i].from == machine->state)
            count++;
    Value result = v_list(CONTAINER(T_LIST, T_STRING), count, NULL, line);
    int index = 0;
    for (size_t i = 0; i < machine->count; i++)
        if (machine->edges[i].from == machine->state)
            result.as.seq->items[index++] = v_string(machine->edges[i].event);
    return result;
}

static void cleanup(void) {
    while (allocations) {
        Allocation *next = allocations->next;
        free(allocations->pointer);
        free(allocations);
        allocations = next;
    }
}
void rt_init(void) {
    if (atexit(cleanup))
        rt_error(0, "cannot register cleanup");
}
static void *memory(size_t n) {
    Allocation *a = malloc(sizeof(*a));
    void *p = calloc(n ? n : 1, 1);
    if (!a || !p)
        rt_error(0, "out of memory");
    a->pointer = p;
    a->next = allocations;
    allocations = a;
    return p;
}
static void *resize(void *p, size_t n) {
    Allocation *a;
    for (a = allocations; a && a->pointer != p; a = a->next) {
    }
    if (!a)
        rt_error(0, "invalid allocation");
    p = realloc(p, n);
    if (!p)
        rt_error(0, "out of memory");
    a->pointer = p;
    return p;
}

Value v_bool(int n) {
    Value value;
    value.type = T_BOOL;
    value.as.i = n != 0;
    return value;
}
Value v_int(int n) {
    Value v;
    v.type = T_INT;
    v.as.i = n;
    return v;
}
Value v_float(float n) {
    Value v;
    v.type = T_FLOAT;
    v.as.f = n;
    return v;
}
static Value string_part(const char *s, size_t bytes) {
    Value v;
    v.type = T_STRING;
    v.as.s = memory(bytes + 1);
    memcpy(v.as.s, s, bytes);
    v.as.s[bytes] = 0;
    return v;
}
Value v_string(const char *s) {
    return string_part(s, strlen(s));
}
static double number(Value v) {
    return v.type == T_INT ? (double)v.as.i : v.as.f;
}
Value v_list(int type, int count, Value *items, int line) {
    Value v;
    int i;
    Sequence *s;
    if (count < 0 || count > MAX_ELEMENTS)
        rt_error(line, "invalid list size");
    v.type = type;
    s = memory(sizeof(*s));
    v.as.seq = s;
    s->length = (size_t)count;
    s->capacity = count ? (size_t)count : 4;
    s->items = memory(s->capacity * sizeof(Value));
    for (i = 0; i < count; i++)
        s->items[i] = items ? v_cast(items[i], ELEM(type), line) : v_zero(ELEM(type), line);
    return v;
}
Value v_zero(int type, int line) {
    if (type == T_BOOL)
        return v_bool(0);
    if (type == T_INT)
        return v_int(0);
    if (type == T_FLOAT)
        return v_float(0);
    if (type == T_STRING)
        return v_string("");
    return v_list(type, 0, NULL, line);
}
Value v_cast(Value v, int type, int line) {
    if (v.type == type)
        return v;
    if (type == T_BOOL && (v.type == T_INT || v.type == T_FLOAT))
        return v_bool(v_truth(v));
    if (v.type == T_BOOL && type == T_INT)
        return v_int(v.as.i);
    if (v.type == T_BOOL && type == T_FLOAT)
        return v_float((float)v.as.i);
    if (v.type == T_INT && type == T_FLOAT)
        return v_float((float)v.as.i);
    if (v.type == T_FLOAT && type == T_INT)
        return v_int(lang_to_int(v.as.f, line));
    if (v.type == T_EMPTY && BASE(type) == T_LIST)
        return v_list(type, 0, NULL, line);
    rt_error(line, "incompatible value type");
    return v;
}
Value v_array(int element, Value size, int line) {
    int n = size.as.i;
    if (n <= 0 || n > MAX_ELEMENTS)
        rt_error(line, "array size must be between 1 and %d", MAX_ELEMENTS);
    return v_list(CONTAINER(T_ARRAY, element), n, NULL, line);
}

static const char *utf8_next(const char *s, int line) {
    unsigned char first = *s++;
    if (first < 0x80)
        return s;
    if (first < 0xc2 || first > 0xf4)
        rt_error(line, "invalid UTF-8");
    unsigned char second = *s;
    if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
        (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90))
        rt_error(line, "invalid UTF-8");
    int remaining = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    while (remaining--)
        if ((*s++ & 0xc0) != 0x80)
            rt_error(line, "invalid UTF-8");
    return s;
}

static size_t utf8_length(const char *s, int line) {
    size_t n = 0;
    for (; *s; s = utf8_next(s, line))
        n++;
    return n;
}

static const char *utf8_skip(const char *s, int count, int line) {
    for (int i = 0; i < count; i++)
        s = utf8_next(s, line);
    return s;
}

Value v_next_char(const char **cursor, int line) {
    const char *start = *cursor;
    *cursor = utf8_next(start, line);
    return string_part(start, *cursor - start);
}

static size_t index_at(Value a, Value i, int allow_end, int line) {
    int n = i.as.i;
    size_t length = a.as.seq->length;
    if (n < 0 || (allow_end ? (size_t)n > length : (size_t)n >= length))
        rt_error(line, "index out of bounds");
    return (size_t)n;
}
Value v_get(Value a, Value i, int line) {
    if (a.type == T_STRING) {
        const char *s = a.as.s;
        if (i.as.i < 0)
            rt_error(line, "index out of bounds");
        for (int j = 0; j < i.as.i && *s; j++)
            s = utf8_next(s, line);
        if (!*s)
            rt_error(line, "index out of bounds");
        return v_next_char(&s, line);
    }
    return a.as.seq->items[index_at(a, i, 0, line)];
}
Value v_set(Value a, Value i, Value b, int line) {
    size_t n = index_at(a, i, 0, line);
    b = v_cast(b, ELEM(a.type), line);
    a.as.seq->items[n] = b;
    return b;
}
int v_truth(Value a) {
    return a.type == T_INT || a.type == T_BOOL ? a.as.i != 0 : a.as.f != 0;
}
Value v_neg(Value a, int line) {
    return a.type == T_INT ? v_int(lang_i_neg(a.as.i, line)) : v_float(-a.as.f);
}

static int compare_numbers(double left, int op, double right) {
    switch (op) {
    case OP_EQ:
        return left == right;
    case OP_NE:
        return left != right;
    case OP_LE:
        return left <= right;
    case OP_GE:
        return left >= right;
    case '<':
        return left < right;
    case '>':
        return left > right;
    default:
        rt_error(0, "invalid comparison");
        return 0;
    }
}
Value v_binary(Value a, int op, Value b, int line) {
    if (a.type == T_BOOL)
        return v_bool(op == OP_EQ ? a.as.i == b.as.i : a.as.i != b.as.i);
    if (a.type == T_STRING) {
        if (op == '+') {
            size_t na = strlen(a.as.s), nb = strlen(b.as.s);
            char *s = memory(na + nb + 1);
            Value v;
            memcpy(s, a.as.s, na);
            memcpy(s + na, b.as.s, nb + 1);
            v.type = T_STRING;
            v.as.s = s;
            return v;
        }
        {
            int c = strcmp(a.as.s, b.as.s);
            return v_bool(compare_numbers(c, op, 0));
        }
    }
    if (is_comparison_operator(op)) {
        double x = number(a), y = number(b);
        if (a.type != b.type) {
            x = (float)x;
            y = (float)y;
        }
        return v_bool(compare_numbers(x, op, y));
    }
    if (numeric_type(a.type, b.type) == T_INT)
        return v_int(lang_i_binary(a.as.i, op, b.as.i, line));
    return v_float(lang_f_binary((float)number(a), op, (float)number(b), line));
}

void v_print(Value a) {
    size_t i;
    if (a.type == T_BOOL)
        fputs(a.as.i ? "true" : "false", stdout);
    else if (a.type == T_INT)
        printf("%d", a.as.i);
    else if (a.type == T_FLOAT)
        printf("%.7g", (double)a.as.f);
    else if (a.type == T_STRING)
        fputs(a.as.s, stdout);
    else {
        putchar('[');
        for (i = 0; i < a.as.seq->length; i++) {
            if (i)
                fputs(", ", stdout);
            v_print(a.as.seq->items[i]);
        }
        putchar(']');
    }
}
Value v_input(int type, int line) {
    if (type == T_INT)
        return v_int(lang_read_int(line));
    if (type == T_FLOAT)
        return v_float(lang_read_float(line));
    {
        char buffer[4096];
        read_line(buffer, sizeof(buffer), line, "expected a string");
        if (type == T_BOOL) {
            char *start = buffer, *end;
            while (isspace((unsigned char)*start))
                start++;
            end = start + strlen(start);
            while (end > start && isspace((unsigned char)end[-1]))
                *--end = 0;
            if (!strcmp(start, "true") || !strcmp(start, "1"))
                return v_bool(1);
            if (!strcmp(start, "false") || !strcmp(start, "0"))
                return v_bool(0);
            rt_error(line, "expected bool: true, false, 1 or 0");
        }
        utf8_length(buffer, line);
        return v_string(buffer);
    }
}

Value v_len(Value a, int line) {
    size_t n = a.type == T_STRING ? utf8_length(a.as.s, line) : a.as.seq->length;
    if (n > INT_MAX)
        rt_error(line, "length overflow");
    return v_int((int)n);
}
Value v_insert(Value a, Value i, Value b, int line) {
    Sequence *s = a.as.seq;
    size_t n = index_at(a, i, 1, line);
    b = v_cast(b, ELEM(a.type), line);
    if (s->length == MAX_ELEMENTS)
        rt_error(line, "list size limit exceeded");
    if (s->length == s->capacity) {
        s->capacity *= 2;
        s->items = resize(s->items, s->capacity * sizeof(Value));
    }
    memmove(s->items + n + 1, s->items + n, (s->length - n) * sizeof(Value));
    s->items[n] = b;
    s->length++;
    return v_int(0);
}
Value v_append(Value a, Value b, int line) {
    return v_insert(a, v_len(a, line), b, line);
}
Value v_remove(Value a, Value i, int line) {
    Sequence *s = a.as.seq;
    size_t n = index_at(a, i, 0, line);
    Value result = s->items[n];
    memmove(s->items + n, s->items + n + 1, (s->length - n - 1) * sizeof(Value));
    s->length--;
    return result;
}
Value v_pop(Value a, int line) {
    if (!a.as.seq->length)
        rt_error(line, "pop from empty list");
    return v_remove(a, v_int((int)a.as.seq->length - 1), line);
}
Value v_abs(Value a, int line) {
    if (a.type == T_INT)
        return a.as.i < 0 ? v_int(lang_i_neg(a.as.i, line)) : a;
    return v_float(fabsf(a.as.f));
}
Value v_sqrt(Value a, int line) {
    double x = number(a);
    if (x < 0)
        rt_error(line, "sqrt of negative number");
    return v_float((float)sqrt(x));
}
Value v_minmax(Value a, Value b, int maximum, int line) {
    int type = numeric_type(a.type, b.type);
    a = v_cast(a, type, line);
    b = v_cast(b, type, line);
    return (maximum ? (number(a) > number(b)) : (number(a) < number(b))) ? a : b;
}

Value v_slice(Value source, Value start, Value count, int line) {
    int length = v_len(source, line).as.i;
    int from = start.as.i, amount = count.as.i;
    if (from < 0 || amount < 0 || from > length || amount > length - from)
        rt_error(line, "slice is out of bounds");
    if (source.type == T_STRING) {
        const char *begin = utf8_skip(source.as.s, from, line);
        const char *end = utf8_skip(begin, amount, line);
        return string_part(begin, end - begin);
    }
    int type = source.type == T_EMPTY ? T_EMPTY : CONTAINER(T_LIST, ELEM(source.type));
    return v_list(type, amount, source.as.seq->items + from, line);
}
Value v_snapshot(Value source, int line) {
    if (source.type == T_STRING)
        return source;
    return v_slice(source, v_int(0), v_len(source, line), line);
}
Value v_reverse(Value source) {
    Value *items = source.as.seq->items;
    size_t n = source.as.seq->length;
    for (size_t i = 0; i < n / 2; i++) {
        Value temp = items[i];
        items[i] = items[n - 1 - i];
        items[n - 1 - i] = temp;
    }
    return source;
}
