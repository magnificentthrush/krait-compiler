#ifndef KRAIT_LEXER_H
#define KRAIT_LEXER_H

void lexer_init(const char *source);

/* Next token, called by the Bison parser. Sets yylval and yylloc. */
int yylex(void);

/* Scan the whole file and print the token table (--tokens). */
void lexer_dump(void);

#endif
