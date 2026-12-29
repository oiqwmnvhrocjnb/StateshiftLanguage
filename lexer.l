%{
#include "compiler.h"
#include "parser.tab.h"
#include <string.h>

static int pending_type, type_angle;

static int keyword(const char *s) {
    if (!strcmp(s, "true") || !strcmp(s, "false"))
        return BOOLEAN;
    static const struct {
        const char *word;
        int token;
    } keywords[] = {
        {"var", VAR},
        {"const", CONST},
        {"input", INPUT},
        {"print", PRINT},
        {"if", IF},
        {"else", ELSE},
        {"while", WHILE},
        {"for", FOR},
        {"foreach", FOREACH},
        {"do", DO},
        {"break", BREAK},
        {"continue", CONTINUE},
        {"func", FUNC},
        {"return", RETURN},
        {"machine", MACHINE},
        {"start", START},
        {"state", STATE},
        {"on", ON},
        {"emit", EMIT},
        {"to", TO},
        {"allowed", ALLOWED},
        {"graph", GRAPH},
        {"verify", VERIFY},
        {"and", AND},
        {"or", OR},
        {"not", NOT},
        {"is", EQ},
        {"setstate", SETSTATE},
        {"reset", RESET},
        {"can", CAN},
    };
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++)
        if (!strcmp(s, keywords[i].word))
            return keywords[i].token;
    if (!strcmp(s, "list")) {
        pending_type = 1;
        return LIST;
    }
    if (!strcmp(s, "array")) {
        pending_type = 1;
        return ARRAY;
    }
    if (!strcmp(s, "int"))
        yylval.n->type = T_INT;
    else if (!strcmp(s, "float"))
        yylval.n->type = T_FLOAT;
    else if (!strcmp(s, "bool"))
        yylval.n->type = T_BOOL;
    else if (!strcmp(s, "string"))
        yylval.n->type = T_STRING;
    else
        return IDENTIFIER;
    return TYPE;
}

#define TOKEN(k) \
    do { \
        yylval.n = node(0, yylineno, copy(yytext), 0, 0, 0); \
        return (k); \
    } while (0)
%}
%option noyywrap yylineno noinput nounput

NAME [A-Za-z_][A-Za-z0-9_]*
INTEGER [0-9]+
REAL (([0-9]+\.[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?|[0-9]+[eE][+-]?[0-9]+)
STRING \"([^\"\\\r\n]|\\[^\r\n])*\"
BADSTR \"([^\"\\\r\n]|\\[^\r\n])*\\?

%%

"//".* ;
[ \t\r\n]+ ;
{NAME} {
    yylval.n = node(0, yylineno, copy(yytext), 0, 0, 0);
    return keyword(yytext);
}
{REAL} { TOKEN(REAL); }
{INTEGER} { TOKEN(INTEGER); }
{STRING} {
    const char *p;
    for (p = yytext + 1; *p; p++)
        if (*p == '\\') {
            p++;
            if (!*p || !strchr("nrt\"\\", *p))
                error(yylineno, "unsupported string escape");
        }
    TOKEN(STRING);
}
"!=" { TOKEN(NE); }
"<=" { TOKEN(LE); }
">=" {
    if (type_angle) {
        yyless(1);
        type_angle = 0;
        TOKEN('>');
    }
    TOKEN(GE);
}
"<" {
    if (pending_type) {
        type_angle = 1;
        pending_type = 0;
    }
    TOKEN('<');
}
">" {
    type_angle = 0;
    TOKEN('>');
}
"->" { TOKEN(ARROW); }
"+="|"-="|"*="|"/="|"%=" { TOKEN(UPDATE); }
"++"|"--" { TOKEN(INCREMENT); }
[-+*/%=<>(){};,:\[\]] { TOKEN(yytext[0]); }
{BADSTR} { error(yylineno, "unclosed string"); }
. { error(yylineno, "invalid token '%s'", yytext); }

%%
