#ifndef LANG_RUNTIME_H
#define LANG_RUNTIME_H
#include <stddef.h>
enum { T_INT = 1, T_FLOAT, T_STRING, T_ARRAY, T_LIST, T_EMPTY, T_BOOL };

enum { OP_EQ = 256, OP_NE, OP_LE, OP_GE };

static inline int is_comparison_operator(int op) {
    return op >= OP_EQ || op == '<' || op == '>';
}

static inline int numeric_type(int left, int right) {
    return left == T_FLOAT || right == T_FLOAT ? T_FLOAT : T_INT;
}

#define BASE(t) ((t) % 16)
#define ELEM(t) ((t) / 16)
#define CONTAINER(k, e) ((k) + 16 * (e))
typedef struct Value Value;
typedef struct Sequence {
    size_t length, capacity;
    Value *items;
} Sequence;
struct Value {
    int type;
    union {
        int i;
        float f;
        char *s;
        Sequence *seq;
    } as;
};
typedef struct Machine Machine;

typedef struct {
    const char *name;
    int terminal;
} MachineState;

typedef struct {
    int from;
    const char *event;
    int to;
    Machine *receiver;
    const char *message;
} MachineEdge;

struct Machine {
    const char *name;
    int state, initial, state_count;
    const MachineState *states;
    const MachineEdge *edges;
    size_t count;
};

int machine_can(const Machine *machine, const char *event);
void machine_emit(Machine *machine, const char *event, int line);
Value machine_allowed(const Machine *machine, int line);
void machine_graph(const Machine *machine);
Value machine_verify(const Machine *machine, int line);
void rt_init(void);
void rt_error(int line, const char *format, ...);
Value v_int(int n);
Value v_bool(int n);
Value v_float(float n);
Value v_next_char(const char **cursor, int line);
Value v_string(const char *s);
Value v_cast(Value v, int type, int line);
Value v_zero(int type, int line);
Value v_array(int element, Value size, int line);
Value v_list(int type, int count, Value *items, int line);
Value v_get(Value seq, Value index, int line);
Value v_set(Value seq, Value index, Value value, int line);
Value v_binary(Value a, int op, Value b, int line);
Value v_neg(Value a, int line);
int v_truth(Value a);
void v_print(Value a);
Value v_slice(Value source, Value start, Value count, int line);
Value v_snapshot(Value source, int line);
Value v_reverse(Value source);
Value v_input(int type, int line);
Value v_len(Value a, int line);
Value v_append(Value a, Value b, int line);
Value v_insert(Value a, Value i, Value b, int line);
Value v_remove(Value a, Value i, int line);
Value v_pop(Value a, int line);
Value v_abs(Value a, int line);
Value v_sqrt(Value a, int line);
Value v_minmax(Value a, Value b, int maximum, int line);
#endif
