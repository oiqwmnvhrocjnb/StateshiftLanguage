#ifndef LANG_COMPILER_H
#define LANG_COMPILER_H
#include "runtime.h"
typedef struct Node Node;

typedef struct {
    Node *init, *condition, *step, *body;
} ForLoop;

struct Node {
    int kind, line, type, flag;
    char *text;
    Node *a, *b, *c, *next;
    union {
        ForLoop for_loop;
        struct {
            Node *initial_state, *states;
        } machine;
        struct {
            Node *transitions;
            int terminal, id;
        } state;
        struct {
            Node *event, *target, *followup;
        } transition;
    } as;
};
enum {
    N_BLOCK = 1,
    N_DECL,
    N_ARRAY,
    N_ASSIGN,
    N_INPUT,
    N_PRINT,
    N_IF,
    N_WHILE,
    N_FOR,
    N_DO,
    N_FOREACH,
    N_BREAK,
    N_CONTINUE,
    N_RETURN,
    N_FUNC,
    N_PARAM,
    N_EXPR,
    N_INT,
    N_FLOAT,
    N_STRING,
    N_NAME,
    N_BINARY,
    N_UNARY,
    N_CALL,
    N_INDEX,
    N_LIST,
    N_BOOL,
    N_MACHINE,
    N_STATE,
    N_TRANSITION,
    N_MACHINE_STATE,
    N_EMIT,
    N_MACHINE_GRAPH,
    N_MACHINE_ALLOWED,
    N_MACHINE_VERIFY,
    N_SETSTATE,
    N_RESET,
    N_MACHINE_CAN,
};
extern Node *program;
Node *node(int kind, int line, char *text, Node *a, Node *b, Node *c);
Node *chain(Node *head, Node *tail);
char *copy(const char *s);
void compile_program(Node *root);
void error(int line, const char *format, ...);
#endif
