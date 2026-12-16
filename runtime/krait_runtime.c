/* Krait runtime library: linked into every compiled program.
 *
 * The x86 code calls these functions with the cdecl convention. Their names and
 * the meaning of their arguments are listed in src/backend/tac.h; the helpers
 * for arithmetic at the end are called by the x86 code directly.
 *
 * Values: int and bool are 32-bit ints, float is a double, and str, list and
 * object are pointers. None is a null pointer. A str is a C string that is never
 * changed after it is made. Memory is never freed: programs are short.
 */
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct KraitList {
    int len;
    int cap;
    int elem;           /* bytes per element: 4 or 8 */
    char *data;
} KraitList;

/* ---- errors --------------------------------------------------------------- */

/* Python stops with a traceback and exit code 1; Krait prints one line. */
void krait_error(const char *fmt, ...)
{
    va_list ap;

    fflush(stdout);
    fprintf(stderr, "error: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(1);
}

void krait_none_error(void)
{
    krait_error("'NoneType' object has no attribute");
}

static void *allocate(size_t size)
{
    void *p = calloc(1, size ? size : 1);
    if (!p)
        krait_error("out of memory");
    return p;
}

/* ---- printing ------------------------------------------------------------- */

/* The text Python's repr() gives a float: the shortest digits that read back
 * as the same number, fixed point when the exponent is between -4 and 15. */
static void float_text(double x, char *out)
{
    char digits[40], buf[48];
    int exp10, n;

    if (isnan(x)) {
        strcpy(out, "nan");
        return;
    }
    if (isinf(x)) {
        strcpy(out, x < 0 ? "-inf" : "inf");
        return;
    }
    if (x == 0) {
        strcpy(out, signbit(x) ? "-0.0" : "0.0");
        return;
    }
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(buf, sizeof buf, "%.*e", precision - 1, x);
        if (strtod(buf, NULL) == x)
            break;
    }
    /* buf is [-]d[.ddd]e[+-]xx: split it into digits and exponent */
    char *p = buf, *e = strchr(buf, 'e');
    int negative = *p == '-';
    if (negative)
        p++;
    n = 0;
    for (; p < e; p++)
        if (*p != '.')
            digits[n++] = *p;
    while (n > 1 && digits[n - 1] == '0')
        n--;
    digits[n] = '\0';
    exp10 = atoi(e + 1);

    char *o = out;
    if (negative)
        *o++ = '-';
    if (exp10 >= -4 && exp10 < 16) {
        if (exp10 < 0) {
            o += sprintf(o, "0.");
            for (int i = -1; i > exp10; i--)
                *o++ = '0';
            o += sprintf(o, "%s", digits);
        } else if (n <= exp10 + 1) {
            o += sprintf(o, "%s", digits);
            for (int i = n; i <= exp10; i++)
                *o++ = '0';
            o += sprintf(o, ".0");
        } else {
            o += sprintf(o, "%.*s.%s", exp10 + 1, digits, digits + exp10 + 1);
        }
    } else {
        *o++ = digits[0];
        if (n > 1)
            o += sprintf(o, ".%s", digits + 1);
        o += sprintf(o, "e%c%02d", exp10 < 0 ? '-' : '+', abs(exp10));
    }
    *o = '\0';
}

void krait_print_int(int x)       { printf("%d", x); }
void krait_print_bool(int x)      { fputs(x ? "True" : "False", stdout); }
void krait_print_str(const char *s) { fputs(s, stdout); }

void krait_print_float(double x)
{
    char text[64];
    float_text(x, text);
    fputs(text, stdout);
}

char *krait_input(void)
{
    size_t len = 0, cap = 64;
    char *line = allocate(cap);
    int c;

    fflush(stdout);
    while ((c = getchar()) != EOF && c != '\n') {
        if (len + 1 >= cap)
            line = realloc(line, cap *= 2);
        line[len++] = (char)c;
    }
    if (c == EOF && len == 0)
        krait_error("EOF when reading a line");
    if (len && line[len - 1] == '\r')
        len--;
    line[len] = '\0';
    return line;
}

/* ---- strings -------------------------------------------------------------- */

char *krait_str_concat(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    char *s = allocate(la + lb + 1);
    memcpy(s, a, la);
    memcpy(s + la, b, lb + 1);
    return s;
}

int krait_str_compare(const char *a, const char *b)
{
    return strcmp(a, b);
}

int krait_str_len(const char *s)
{
    return (int)strlen(s);
}

char *krait_str_index(const char *s, int i)
{
    int len = (int)strlen(s);
    if (i < 0)
        i += len;
    if (i < 0 || i >= len)
        krait_error("string index out of range");
    char *c = allocate(2);
    c[0] = s[i];
    return c;
}

char *krait_str_from_int(int x)
{
    char *s = allocate(16);
    sprintf(s, "%d", x);
    return s;
}

char *krait_str_from_bool(int x)
{
    return x ? "True" : "False";
}

char *krait_str_from_float(double x)
{
    char *s = allocate(64);
    float_text(x, s);
    return s;
}

/* Python's int() and float() allow spaces around the number, and _ between digits. */
static const char *trimmed(const char *s, char *buf, size_t size)
{
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')
        s++;
    size_t n = 0;
    for (; *s && n + 1 < size; s++)
        if (*s != '_')
            buf[n++] = *s;
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t' || buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        n--;
    buf[n] = '\0';
    return buf;
}

int krait_int_from_str(const char *s)
{
    char buf[256], *end;
    const char *t = trimmed(s, buf, sizeof buf);

    errno = 0;
    long long v = strtoll(t, &end, 10);
    if (*t == '\0' || *end != '\0' || (t[0] != '-' && t[0] != '+' && (t[0] < '0' || t[0] > '9')))
        krait_error("invalid literal for int() with base 10: '%s'", s);
    return (int)(unsigned)v;    /* int is 32 bits: keep the low bits */
}

double krait_float_from_str(const char *s)
{
    char buf[256], *end;
    const char *t = trimmed(s, buf, sizeof buf);
    double v = strtod(t, &end);
    if (*t == '\0' || *end != '\0')
        krait_error("could not convert string to float: '%s'", s);
    return v;
}

/* ---- lists ---------------------------------------------------------------- */

KraitList *krait_list_new(int elem)
{
    KraitList *list = allocate(sizeof *list);
    list->elem = elem;
    return list;
}

int krait_list_len(KraitList *list)
{
    return list->len;
}

void *krait_list_at(KraitList *list, int i)
{
    if (i < 0)
        i += list->len;
    if (i < 0 || i >= list->len)
        krait_error("list index out of range");
    return list->data + (size_t)i * list->elem;
}

static void reserve(KraitList *list, int count)
{
    if (count <= list->cap)
        return;
    int cap = list->cap ? list->cap : 4;
    while (cap < count)
        cap *= 2;
    list->data = realloc(list->data, (size_t)cap * list->elem);
    if (!list->data)
        krait_error("out of memory");
    list->cap = cap;
}

void *krait_list_push(KraitList *list)
{
    reserve(list, list->len + 1);
    char *slot = list->data + (size_t)list->len * list->elem;
    memset(slot, 0, list->elem);
    list->len++;
    return slot;
}

/* The element stays where it was, so its address is valid until the next push. */
void *krait_list_pop(KraitList *list)
{
    if (list->len == 0)
        krait_error("pop from empty list");
    list->len--;
    return list->data + (size_t)list->len * list->elem;
}

KraitList *krait_list_repeat(KraitList *list, int times)
{
    KraitList *copy = krait_list_new(list->elem);
    if (times <= 0 || list->len == 0)
        return copy;
    size_t bytes = (size_t)list->len * list->elem;
    reserve(copy, list->len * times);
    for (int i = 0; i < times; i++)
        memcpy(copy->data + i * bytes, list->data, bytes);
    copy->len = list->len * times;
    return copy;
}

/* ---- objects -------------------------------------------------------------- */

void *krait_new(int size)
{
    return allocate(size);
}

/* ---- arithmetic that follows Python --------------------------------------- */

int krait_int_floordiv(int a, int b)
{
    if (b == 0)
        krait_error("integer division or modulo by zero");
    if (b == -1)
        return (int)(0u - (unsigned)a);         /* INT_MIN // -1 would trap */
    int q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

int krait_int_mod(int a, int b)
{
    if (b == 0)
        krait_error("integer division or modulo by zero");
    if (b == -1)
        return 0;
    int r = a % b;
    if (r != 0 && ((r < 0) != (b < 0)))
        r += b;
    return r;
}

int krait_int_pow(int base, int exp)
{
    unsigned result = 1, b = (unsigned)base;
    if (exp < 0) {
        /* Python gives a float here; Krait's int result keeps its whole part */
        return (int)pow((double)base, (double)exp);
    }
    while (exp) {
        if (exp & 1)
            result *= b;
        b *= b;
        exp >>= 1;
    }
    return (int)result;
}

double krait_float_div(double a, double b)
{
    if (b == 0)
        krait_error("float division by zero");
    return a / b;
}

double krait_float_mod(double a, double b)
{
    if (b == 0)
        krait_error("float modulo by zero");
    double r = fmod(a, b);
    if (r != 0) {
        if ((r < 0) != (b < 0))
            r += b;
    } else {
        r = copysign(0.0, b);
    }
    return r;
}

double krait_float_floordiv(double a, double b)
{
    if (b == 0)
        krait_error("float floor division by zero");
    /* the same steps as CPython's float_floor_div */
    double mod = fmod(a, b);
    double div = (a - mod) / b;
    if (mod != 0 && ((b < 0) != (mod < 0)))
        div -= 1.0;
    if (div != 0) {
        double floordiv = floor(div);
        if (div - floordiv > 0.5)
            floordiv += 1.0;
        return floordiv;
    }
    return copysign(0.0, a / b);
}

double krait_float_pow(double a, double b)
{
    if (a == 0 && b < 0)
        krait_error("0.0 cannot be raised to a negative power");
    if (a < 0 && b != floor(b))
        krait_error("negative number cannot be raised to a fractional power");
    return pow(a, b);
}
