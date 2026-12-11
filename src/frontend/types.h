#ifndef KRAIT_TYPES_H
#define KRAIT_TYPES_H

#include "ast.h"

typedef enum TypeKind {
    TY_ERROR,       /* already reported; accepted everywhere to avoid repeat errors */
    TY_NONE, TY_BOOL, TY_INT, TY_FLOAT, TY_STR, TY_LIST, TY_CLASS
} TypeKind;

struct Type {
    TypeKind kind;
    Type *elem;         /* TY_LIST */
    ClassDef *cls;      /* TY_CLASS */
};

extern Type type_error, type_none, type_bool, type_int, type_float, type_str;

Type *type_list(Type *elem);
Type *type_class(ClassDef *cls);

bool type_equal(const Type *a, const Type *b);
bool type_is_number(const Type *t);         /* bool, int or float */
const char *type_text(const Type *t);       /* "list[int]" */

/* Bytes a variable of this type needs on 32-bit x86. Strings, lists and
 * objects are references. */
int type_size(const Type *t);

#endif
