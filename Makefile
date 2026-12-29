CC = clang
YACC = yacc
FLEX = flex
CFLAGS = -D_POSIX_C_SOURCE=200809L -std=c17 -Wall -Wextra

all: translator

parser.tab.c: parser.y compiler.h runtime.h
	$(YACC) -d -b parser parser.y

parser.tab.h: parser.tab.c
	@test -f parser.tab.h || $(YACC) -d -b parser parser.y

lexer.c: lexer.l parser.tab.h compiler.h
	$(FLEX) -o lexer.c lexer.l

translator: parser.tab.c lexer.c compiler.c compiler.h runtime.h
	$(CC) $(CFLAGS) -o translator parser.tab.c lexer.c compiler.c -lm

demo: translator examples/demo.src runtime.c runtime.h
	./translator < examples/demo.src > demo.c
	$(CC) $(CFLAGS) -o demo demo.c runtime.c -lm

clean:
	rm -f translator lexer.c parser.tab.c parser.tab.h demo demo.c

.PHONY: all clean
