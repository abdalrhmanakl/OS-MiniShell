%top{
#define _POSIX_C_SOURCE 200809L
}
%{
/* Flex scanner for one command line. INITIAL covers the first word.
 * In ARGS, '=' belongs to a word, so echo a=b keeps a single argument. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"
#include "shell.tab.h"

/* Bison keeps each word after Flex has moved on to the next token. */
static int save_word(const char *text) {
    yylval.str = strdup(text);
    if (!yylval.str) {
        perror("minishell: strdup");
        exit(EXIT_FAILURE);
    }
    return WORD;
}
%}

%option noyywrap nounput noinput nodefault
%s ARGS
FIRST   [^ \t\r\n|<>&=#][^ \t\r\n|<>&=]*
ARG     [^ \t\r\n|<>&#][^ \t\r\n|<>&]*

%%

[ \t\r]+               { /* Ignore horizontal whitespace. */ }
#[^\n]*                 { /* A comment begins at a token boundary. */ }
">>"                    { return REDIR_APPEND; }
">"                     { return REDIR_OUT; }
"<"                     { return REDIR_IN; }
"|"                     { return PIPE; }
"&"                     { return BG; }
"\n"                    { BEGIN(INITIAL); return NEWLINE; }

 /* Leave the '=' in the scanner so the next call returns ASSIGN. */
<INITIAL>{FIRST}/"="    { return save_word(yytext); }
<INITIAL>"="            { BEGIN(ARGS); return ASSIGN; }
<INITIAL>{FIRST}        { BEGIN(ARGS); return save_word(yytext); }
<ARGS>{ARG}             { return save_word(yytext); }

%%
