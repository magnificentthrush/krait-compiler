#include "types.h"

/* The simple types exist once and are shared. TY_ERROR is given to an
 * expression that already has an error, so no further errors follow from it. */
Type type_error = {TY_ERROR, NULL, NULL};
Type type_none  = {TY_NONE, NULL, NULL};
Type type_bool  = {TY_BOOL, NULL, NULL};
Type type_int   = {TY_INT, NULL, NULL};
Type type_float = {TY_FLOAT, NULL, NULL};
Type type_str   = {TY_STR, NULL, NULL};

/* list[elem] */
Type *type_list(Type *elem)
{
    Type *t = xalloc(sizeof(Type));
    t->kind = TY_LIST;
    t->elem = elem;
    return t;
}

/* The type of objects of a class. */
Type *type_class(ClassDef *cls)
{
    Type *t = xalloc(sizeof(Type));
    t->kind = TY_CLASS;
    t->cls = cls;
    return t;
}

/* Same type? Lists compare their element types, classes must be the same class. */
bool type_equal(const Type *a, const Type *b)
{
    if (a->kind != b->kind) return false;
    if (a->kind == TY_LIST) return type_equal(a->elem, b->elem);
    if (a->kind == TY_CLASS) return a->cls == b->cls;
    return true;
}

/* bool, int and float can all be used in arithmetic. */
bool type_is_number(const Type *t)
{
    return t->kind == TY_BOOL || t->kind == TY_INT || t->kind == TY_FLOAT;
}

/* The type as Python writes it, for messages and printing. */
const char *type_text(const Type *t)
{
    switch (t->kind) {
    case TY_ERROR: return "?";
    case TY_NONE:  return "None";
    case TY_BOOL:  return "bool";
    case TY_INT:   return "int";
    case TY_FLOAT: return "float";
    case TY_STR:   return "str";
    case TY_LIST:  return format("list[%s]", type_text(t->elem));
    case TY_CLASS: return t->cls->name;
    }
    return "?";
}

/* Bytes needed on 32-bit x86: float 8, everything else 4 (int, bool, and
 * references to strings, lists and objects). */
int type_size(const Type *t)
{
    switch (t->kind) {
    case TY_ERROR:
    case TY_NONE:  return 0;
    case TY_FLOAT: return 8;
    default:       return 4;
    }
}
