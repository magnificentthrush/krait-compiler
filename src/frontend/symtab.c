/* SYMBOL TABLES. Each scope (global, a function, a class) is a hash table of
 * symbols, with a link to its parent scope for lookups. */
#include "symtab.h"

#include <stdio.h>
#include <string.h>

/* djb2 string hash: picks the bucket of the hash table for a name. */
static unsigned hash(const char *name)
{
    unsigned h = 5381;
    while (*name)
        h = h * 33 + (unsigned char)*name++;
    return h % SCOPE_BUCKETS;
}

/* A new empty scope inside 'parent' (NULL for the outermost one). */
Scope *scope_new(const char *name, Scope *parent)
{
    Scope *scope = xalloc(sizeof(Scope));
    scope->name = name;
    scope->parent = parent;
    scope->symbols = list_new();
    scope->will_assign = list_new();
    return scope;
}

/* Look a name up in this scope only (lookup() in sema.c walks the parents). */
Symbol *scope_find(const Scope *scope, const char *name)
{
    for (Symbol *s = scope->buckets[hash(name)]; s; s = s->next)
        if (strcmp(s->name, name) == 0)
            return s;
    return NULL;
}

/* Add a symbol to the scope. Variables, parameters and fields also get
 * STORAGE: their size (4 or 8 bytes) and their offset, which is the total
 * size of the ones before them. Parameters and locals are counted apart.
 * The back end uses these offsets directly. */
Symbol *scope_define(Scope *scope, const char *name, SymbolKind kind, Type *type, Loc loc)
{
    Symbol *s = xalloc(sizeof(Symbol));
    unsigned bucket = hash(name);

    s->name = name;
    s->kind = kind;
    s->type = type;
    s->loc = loc;
    s->next = scope->buckets[bucket];
    scope->buckets[bucket] = s;
    list_add(scope->symbols, s);

    if (kind == SYM_GLOBAL || kind == SYM_LOCAL || kind == SYM_PARAM || kind == SYM_FIELD) {
        int *area = kind == SYM_PARAM ? &scope->param_bytes : &scope->var_bytes;
        s->size = type_size(type);
        s->offset = *area;
        *area += s->size;
    }
    return s;
}

/* A function's type as text, for example (Point, int) -> float. */
const char *signature_text(const FuncDef *func)
{
    StrBuf sb = {0};

    sb_text(&sb, "(");
    for (int i = 0; i < func->params->count; i++) {
        const Param *p = func->params->items[i];
        sb_text(&sb, i ? ", " : "");
        sb_text(&sb, p->sym ? type_text(p->sym->type) : "?");
    }
    sb_text(&sb, format(") -> %s", type_text(func->type)));
    return sb_str(&sb);
}

static const char *kind_text(SymbolKind kind)
{
    switch (kind) {
    case SYM_GLOBAL:  return "global";
    case SYM_LOCAL:   return "local";
    case SYM_PARAM:   return "param";
    case SYM_FIELD:   return "field";
    case SYM_FUNC:    return "function";
    case SYM_METHOD:  return "method";
    case SYM_CLASS:   return "class";
    case SYM_BUILTIN: return "built-in";
    }
    return "?";
}

static const char *symbol_type_text(const Symbol *s)
{
    if (s->func) return signature_text(s->func);
    if (s->cls)  return s->cls->is_struct ? "struct" : "class";
    return type_text(s->type);
}

/* Print one scope as a table: name, kind, type, size, offset, line. */
static void scope_print(const char *title, const Scope *scope)
{
    int width = 4;

    printf("%s\n", title);
    if (scope->symbols->count == 0) {
        printf("  (empty)\n\n");
        return;
    }
    for (int i = 0; i < scope->symbols->count; i++) {
        int len = (int)strlen(symbol_type_text(scope->symbols->items[i]));
        if (len > width) width = len;
    }
    printf("  %-14s %-9s %-*s %5s %7s %5s\n", "NAME", "KIND", width, "TYPE",
           "SIZE", "OFFSET", "LINE");
    for (int i = 0; i < scope->symbols->count; i++) {
        const Symbol *s = scope->symbols->items[i];
        bool stored = s->kind <= SYM_FIELD;
        printf("  %-14s %-9s %-*s %5s %7s %5d\n", s->name, kind_text(s->kind),
               width, symbol_type_text(s),
               stored ? format("%d", s->size) : "-",
               stored ? format("%d", s->offset) : "-", s->loc.line);
    }
    printf("\n");
}

static void func_print(const FuncDef *f)
{
    scope_print(format("%s %s%s%s: %d bytes of parameters, %d bytes of locals",
                       f->owner ? "Method" : "Function",
                       f->owner ? f->owner->name : "", f->owner ? "." : "", f->name,
                       f->scope->param_bytes, f->scope->var_bytes), f->scope);
}

/* --symbols: print the global scope, each class with its methods, and each
 * function. */
void symbols_print(const Program *program)
{
    scope_print(format("Global scope: %d bytes of variables", program->globals->var_bytes),
                program->globals);
    for (int i = 0; i < program->classes->count; i++) {
        const ClassDef *c = program->classes->items[i];
        scope_print(format("%s %s: %d bytes per object", c->is_struct ? "Struct" : "Class",
                           c->name, c->scope->var_bytes), c->scope);
        for (int j = 0; j < c->methods->count; j++)
            func_print(c->methods->items[j]);
    }
    for (int i = 0; i < program->funcs->count; i++)
        func_print(program->funcs->items[i]);
}
