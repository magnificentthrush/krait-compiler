#include "types.h"

Type type_error = {TY_ERROR, NULL, NULL};
Type type_none  = {TY_NONE, NULL, NULL};
Type type_bool  = {TY_BOOL, NULL, NULL};
Type type_int   = {TY_INT, NULL, NULL};
Type type_float = {TY_FLOAT, NULL, NULL};
Type type_str   = {TY_STR, NULL, NULL};

Type *type_list(Type *elem)
{
    Type *t = xalloc(sizeof(Type));
    t->kind = TY_LIST;
    t->elem = elem;
    return t;
}

Type *type_class(ClassDef *cls)
{
    Type *t = xalloc(sizeof(Type));
    t->kind = TY_CLASS;
    t->cls = cls;
    return t;
}

bool type_equal(const Type *a, const Type *b)
{
    if (a->kind != b->kind) return false;
    if (a->kind == TY_LIST) return type_equal(a->elem, b->elem);
    if (a->kind == TY_CLASS) return a->cls == b->cls;
    return true;
}

bool type_is_number(const Type *t)
{
    return t->kind == TY_BOOL || t->kind == TY_INT || t->kind == TY_FLOAT;
}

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

int type_size(const Type *t)
{
    switch (t->kind) {
    case TY_ERROR:
    case TY_NONE:  return 0;
    case TY_FLOAT: return 8;
    default:       return 4;
    }
}
