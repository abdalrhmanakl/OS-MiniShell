# Build the scanner and parser from their specifications before linking.
CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g
TARGET = minishell
OBJS = shell.tab.o lex.yy.o main.o builtins.o executor.o

.PHONY: all clean test
all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

# One Bison invocation generates both outputs, including token definitions.
shell.tab.c shell.tab.h &: shell.y shell.h
	bison -d shell.y

lex.yy.c: shell.l shell.tab.h shell.h
	flex shell.l

shell.tab.o: shell.tab.c shell.tab.h shell.h
lex.yy.o: lex.yy.c shell.tab.h shell.h
main.o: main.c shell.h executor.h
builtins.o: builtins.c builtins.h shell.h
executor.o: executor.c executor.h builtins.h shell.h

# Tests run in a temporary directory and leave the submission untouched.
test: $(TARGET)
	sh tests/test.sh

clean:
	rm -f $(TARGET) $(OBJS) lex.yy.c shell.tab.c shell.tab.h
