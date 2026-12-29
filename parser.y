%{
#include "compiler.h"

int yylex(void);
void yyerror(const char *s);
extern int yylineno;

#define N(k, t, a, b, c) node(k, (t)->line, (t)->text, a, b, c)
%}

%union {
    Node *n;
    int type;
}
%token <n> IDENTIFIER INTEGER REAL STRING BOOLEAN TYPE LIST ARRAY
%token <n> VAR CONST INPUT PRINT IF ELSE WHILE FOR FOREACH DO BREAK CONTINUE FUNC RETURN
%token <n> MACHINE START STATE ON EMIT TO ARROW SETSTATE RESET CAN ALLOWED GRAPH VERIFY
%token <n> EQ NE LE GE AND OR NOT UPDATE INCREMENT
%token <n> '+' '-' '*' '/' '%' '=' '<' '>' '(' ')' '{' '}' ';' ',' ':' '[' ']'
%type <n> items item statement block stmts declaration change expr args arguments
%type <n> init test step params parameters param else_opt
%type <n> states state_decl transitions transition followup
%type <type> type type_opt decl_type_opt
%left OR
%left AND
%nonassoc EQ NE LE GE '<' '>'
%left '+' '-'
%left '*' '/' '%'
%right UNARY
%left '['

%%

program:
    items {
        program = $1;
    };
items:
    { $$ = 0; }
  | items item {
        $$ = chain($1, $2);
    };
item:
    statement
  | MACHINE IDENTIFIER '{' START IDENTIFIER ';' states '}' {
        $$ = N(N_MACHINE, $2, 0, 0, 0);
        $$->as.machine.initial_state = $5;
        $$->as.machine.states = $7;
    }
  | FUNC IDENTIFIER '(' params ')' type_opt block {
        $$ = N(N_FUNC, $2, $4, $7, 0);
        $$->type = $6;
    };
states:
    state_decl
  | states state_decl {
        $$ = chain($1, $2);
    };
state_decl:
    STATE IDENTIFIER ';' {
        $$ = N(N_STATE, $2, 0, 0, 0);
        $$->as.state.terminal = 1;
    }
  | STATE IDENTIFIER '{' transitions '}' {
        $$ = N(N_STATE, $2, 0, 0, 0);
        $$->as.state.transitions = $4;
    };
transitions:
    { $$ = 0; }
  | transition transitions {
        $$ = $1;
        $$->next = $2;
    };
transition:
    ON IDENTIFIER ARROW IDENTIFIER followup ';' {
        $$ = N(N_TRANSITION, $1, 0, 0, 0);
        $$->as.transition.event = $2;
        $$->as.transition.target = $4;
        $$->as.transition.followup = $5;
    };
followup:
    { $$ = 0; }
  | EMIT IDENTIFIER TO IDENTIFIER {
        $$ = N(N_EMIT, $4, $2, 0, 0);
    };

params:
    { $$ = 0; }
  | parameters;
parameters:
    param
  | parameters ',' param {
        $$ = chain($1, $3);
    };
param:
    IDENTIFIER type_opt {
        $$ = N(N_PARAM, $1, 0, 0, 0);
        $$->type = $2;
    };
type_opt:
    { $$ = T_INT; }
  | ':' type {
        $$ = $2;
    };
type:
    TYPE {
        $$ = $1->type;
    }
  | LIST '<' TYPE '>' {
        $$ = CONTAINER(T_LIST, $3->type);
    }
  | ARRAY '<' TYPE '>' {
        $$ = CONTAINER(T_ARRAY, $3->type);
    };

block:
    '{' stmts '}' {
        $$ = N(N_BLOCK, $1, $2, 0, 0);
    };
stmts:
    { $$ = 0; }
  | stmts statement {
        $$ = chain($1, $2);
    };
decl_type_opt:
    { $$ = 0; }
  | ':' type { $$ = $2; };
declaration:
    VAR IDENTIFIER decl_type_opt '=' expr {
        $$ = N(N_DECL, $2, $5, 0, 0);
        $$->type = $3;
    }
  | CONST IDENTIFIER decl_type_opt '=' expr {
        $$ = N(N_DECL, $2, $5, 0, 0);
        $$->type = $3;
        $$->flag = 1;
    }
  | VAR IDENTIFIER '[' expr ']' type_opt {
        $$ = N(N_ARRAY, $2, $4, 0, 0);
        $$->type = $6;
    };
change:
    expr '=' expr {
        $$ = N(N_ASSIGN, $2, $1, $3, 0);
    }
  | expr UPDATE expr {
        $$ = N(N_ASSIGN, $2, $1, $3, 0);
    }
  | expr INCREMENT {
        $$ = N(N_ASSIGN, $2, $1, node(N_INT, $2->line, copy("1"), 0, 0, 0), 0);
    };
statement:
    declaration ';'
  | change ';'
  | EMIT IDENTIFIER TO IDENTIFIER ';' {
        $$ = N(N_EMIT, $4, $2, 0, 0);
        $$->line = $1->line;
    }
  | EMIT '(' expr ')' TO IDENTIFIER ';' {
        $$ = N(N_EMIT, $6, $3, 0, 0);
        $$->flag = 1;
        $$->line = $1->line;
    }
  | GRAPH IDENTIFIER ';' {
        $$ = N(N_MACHINE_GRAPH, $2, 0, 0, 0);
        $$->line = $1->line;
    }
  | SETSTATE IDENTIFIER IDENTIFIER ';' {
        $$ = N(N_SETSTATE, $2, $3, 0, 0);
        $$->line = $1->line;
    }
  | RESET IDENTIFIER ';' {
        $$ = N(N_RESET, $2, 0, 0, 0);
        $$->line = $1->line;
    }
  | INPUT expr ';' {
        $$ = N(N_INPUT, $1, $2, 0, 0);
    }
  | PRINT arguments ';' {
        $$ = N(N_PRINT, $1, $2, 0, 0);
    }
  | IF '(' expr ')' block else_opt {
        $$ = N(N_IF, $1, $3, $5, $6);
    }
  | WHILE '(' expr ')' block {
        $$ = N(N_WHILE, $1, $3, $5, 0);
    }
  | DO block WHILE '(' expr ')' ';' {
        $$ = N(N_DO, $1, $2, $5, 0);
    }
  | FOR '(' init ';' test ';' step ')' block {
        $$ = N(N_FOR, $1, 0, 0, 0);
        $$->as.for_loop = (ForLoop){.init = $3, .condition = $5, .step = $7, .body = $9};
    }
  | FOREACH '(' VAR IDENTIFIER ':' expr ')' block {
        $$ = N(N_FOREACH, $4, $6, $8, 0);
    }
  | BREAK ';' {
        $$ = N(N_BREAK, $1, 0, 0, 0);
    }
  | CONTINUE ';' {
        $$ = N(N_CONTINUE, $1, 0, 0, 0);
    }
  | RETURN expr ';' {
        $$ = N(N_RETURN, $1, $2, 0, 0);
    }
  | expr ';' {
        $$ = node(N_EXPR, $1->line, 0, $1, 0, 0);
    }
  | block;
else_opt:
    { $$ = 0; }
  | ELSE block {
        $$ = $2;
    }
  | ELSE IF '(' expr ')' block else_opt {
        $$ = N(N_IF, $2, $4, $6, $7);
    };
init:
    { $$ = 0; }
  | declaration
  | change;
test:
    { $$ = node(N_INT, yylineno, copy("1"), 0, 0, 0); }
  | expr;
step:
    { $$ = 0; }
  | change;
args:
    { $$ = 0; }
  | arguments;
arguments:
    expr
  | arguments ',' expr {
        $$ = chain($1, $3);
    };

expr:
    INTEGER {
        $$ = N(N_INT, $1, 0, 0, 0);
    }
  | BOOLEAN {
        $$ = N(N_BOOL, $1, 0, 0, 0);
    }
  | REAL {
        $$ = N(N_FLOAT, $1, 0, 0, 0);
    }
  | STRING {
        $$ = N(N_STRING, $1, 0, 0, 0);
    }
  | IDENTIFIER {
        $$ = N(N_NAME, $1, 0, 0, 0);
    }
  | IDENTIFIER '(' args ')' {
        $$ = N(N_CALL, $1, $3, 0, 0);
    }
  | CAN '(' IDENTIFIER ',' expr ')' {
        $$ = N(N_MACHINE_CAN, $3, $5, 0, 0);
        $$->line = $1->line;
    }
  | ALLOWED '(' IDENTIFIER ')' {
        $$ = N(N_MACHINE_ALLOWED, $3, 0, 0, 0);
        $$->line = $1->line;
    }
  | VERIFY '(' IDENTIFIER ')' {
        $$ = N(N_MACHINE_VERIFY, $3, 0, 0, 0);
        $$->line = $1->line;
    }
  | STATE '(' IDENTIFIER ')' {
        $$ = N(N_MACHINE_STATE, $3, 0, 0, 0);
        $$->line = $1->line;
    }
  | TYPE '(' expr ')' {
        $$ = N(N_CALL, $1, $3, 0, 0);
    }
  | expr '[' expr ']' {
        $$ = N(N_INDEX, $2, $1, $3, 0);
    }
  | '[' args ']' {
        $$ = N(N_LIST, $1, $2, 0, 0);
    }
  | '(' expr ')' {
        $$ = $2;
    }
  | '-' expr %prec UNARY {
        $$ = N(N_UNARY, $1, $2, 0, 0);
    }
  | NOT expr %prec UNARY {
        $$ = N(N_UNARY, $1, $2, 0, 0);
    }
  | expr '+' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '-' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '*' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '/' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '%' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '<' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr '>' expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr EQ expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr NE expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr LE expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr GE expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr AND expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    }
  | expr OR expr {
        $$ = N(N_BINARY, $2, $1, $3, 0);
    };

%%

void yyerror(const char *s) {
    error(yylineno, "%s", s);
}
