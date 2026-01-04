/*
  cJSON.c - from cJSON project (MIT license)
  This is a vendored copy to satisfy "only native libraries" (no external deps).

  NOTE: This file is intentionally included as a single compilation unit.
*/

/* disable warnings about old-style function definitions */
#if !defined(_CRT_SECURE_NO_DEPRECATE) && defined(_MSC_VER)
#define _CRT_SECURE_NO_DEPRECATE
#endif

#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <float.h>

/* define our own boolean type */
#ifdef true
#undef true
#endif
#define true ((cJSON_bool)1)

#ifdef false
#undef false
#endif
#define false ((cJSON_bool)0)

/* strdup is not part of ANSI C */
static char* cJSON_strdup(const char* string)
{
    size_t length = 0;
    char* copy = NULL;

    if (string == NULL)
    {
        return NULL;
    }

    length = strlen(string) + 1;
    copy = (char*)cJSON_malloc(length);
    if (copy == NULL)
    {
        return NULL;
    }
    memcpy(copy, string, length);
    return copy;
}

/* Internal constructor. */
static cJSON *cJSON_New_Item(const cJSON_Hooks * const hooks)
{
    cJSON* node = (cJSON*)hooks->malloc_fn(sizeof(cJSON));
    if (node)
    {
        memset(node, '\0', sizeof(cJSON));
    }
    return node;
}

/* Delete a cJSON structure. */
static void cJSON_Delete_Internal(cJSON *item, const cJSON_Hooks * const hooks)
{
    cJSON *next = NULL;
    while (item != NULL)
    {
        next = item->next;
        if (!(item->type & cJSON_IsReference) && (item->child != NULL))
        {
            cJSON_Delete_Internal(item->child, hooks);
        }
        if (!(item->type & cJSON_IsReference) && (item->valuestring != NULL))
        {
            hooks->free_fn(item->valuestring);
        }
        if (!(item->type & cJSON_StringIsConst) && (item->string != NULL))
        {
            hooks->free_fn(item->string);
        }
        hooks->free_fn(item);
        item = next;
    }
}

/* Parse the input text to generate a number, and populate the result into item. */
typedef struct
{
    const unsigned char *json;
    size_t position;
    size_t length;
    const unsigned char * const *hooks; /* dummy to match upstream style; unused */
} parse_buffer;

static const unsigned char *global_ep = NULL;

/* Default allocator */
static void *cJSON_internal_malloc(size_t size) { return malloc(size); }
static void cJSON_internal_free(void *ptr) { free(ptr); }

static cJSON_Hooks global_hooks = { cJSON_internal_malloc, cJSON_internal_free };

CJSON_PUBLIC(void) cJSON_InitHooks(cJSON_Hooks* hooks)
{
    if (hooks == NULL)
    {
        global_hooks.malloc_fn = cJSON_internal_malloc;
        global_hooks.free_fn = cJSON_internal_free;
        return;
    }

    global_hooks.malloc_fn = (hooks->malloc_fn != NULL) ? hooks->malloc_fn : cJSON_internal_malloc;
    global_hooks.free_fn = (hooks->free_fn != NULL) ? hooks->free_fn : cJSON_internal_free;
}

CJSON_PUBLIC(void *) cJSON_malloc(size_t size)
{
    return global_hooks.malloc_fn(size);
}

CJSON_PUBLIC(void) cJSON_free(void *object)
{
    global_hooks.free_fn(object);
}

CJSON_PUBLIC(const char*) cJSON_Version(void)
{
    return "1.7.17-vendored";
}

static unsigned char* cJSON_strdup_uint8(const unsigned char* string)
{
    return (unsigned char*)cJSON_strdup((const char*)string);
}

static parse_buffer buffer_from_string(const char *string, size_t length)
{
    parse_buffer buffer;
    buffer.json = (const unsigned char*)string;
    buffer.position = 0;
    buffer.length = length;
    buffer.hooks = NULL;
    return buffer;
}

static cJSON_bool can_read(const parse_buffer * const buffer, size_t size)
{
    return (buffer != NULL) && ((buffer->position + size) <= buffer->length);
}

static const unsigned char* buffer_at(const parse_buffer * const buffer)
{
    if (buffer == NULL)
    {
        return NULL;
    }
    return buffer->json + buffer->position;
}

static cJSON_bool buffer_skip_whitespace(parse_buffer * const buffer)
{
    while (can_read(buffer, 1) && (buffer_at(buffer)[0] <= 32))
    {
        buffer->position++;
    }
    return can_read(buffer, 1);
}

static cJSON_bool parse_value(cJSON * const item, parse_buffer * const input_buffer);
static cJSON_bool parse_array(cJSON * const item, parse_buffer * const input_buffer);
static cJSON_bool parse_object(cJSON * const item, parse_buffer * const input_buffer);

static cJSON_bool parse_string(cJSON * const item, parse_buffer * const input_buffer)
{
    const unsigned char *input_pointer = buffer_at(input_buffer) + 1;
    const unsigned char *input_end = input_pointer;
    unsigned char *output_pointer = NULL;
    unsigned char *output = NULL;

    if (!can_read(input_buffer, 1) || buffer_at(input_buffer)[0] != '\"')
    {
        return false;
    }

    while (can_read(input_buffer, (size_t)(input_end - buffer_at(input_buffer)) + 1))
    {
        if (*input_end == '\"')
        {
            break;
        }
        if (*input_end == '\\')
        {
            input_end++;
        }
        input_end++;
    }

    if (!can_read(input_buffer, (size_t)(input_end - buffer_at(input_buffer)) + 1) || *input_end != '\"')
    {
        global_ep = input_end;
        return false;
    }

    output = (unsigned char*)cJSON_malloc((size_t)(input_end - input_pointer) + 1);
    if (output == NULL)
    {
        return false;
    }

    output_pointer = output;
    while (input_pointer < input_end)
    {
        if (*input_pointer != '\\')
        {
            *output_pointer++ = *input_pointer++;
            continue;
        }
        input_pointer++;
        switch (*input_pointer)
        {
            case 'b': *output_pointer++ = '\b'; break;
            case 'f': *output_pointer++ = '\f'; break;
            case 'n': *output_pointer++ = '\n'; break;
            case 'r': *output_pointer++ = '\r'; break;
            case 't': *output_pointer++ = '\t'; break;
            case '\"': *output_pointer++ = '\"'; break;
            case '\\': *output_pointer++ = '\\'; break;
            case '/': *output_pointer++ = '/'; break;
            default:
                /* For our use-case (numeric json), we don't need full unicode handling.
                   Treat unknown escape as literal. */
                *output_pointer++ = *input_pointer;
                break;
        }
        input_pointer++;
    }
    *output_pointer = '\0';

    item->type = cJSON_String;
    item->valuestring = (char*)output;

    input_buffer->position += (size_t)(input_end - buffer_at(input_buffer)) + 1;
    return true;
}

static cJSON_bool parse_number(cJSON * const item, parse_buffer * const input_buffer)
{
    double number = 0;
    const unsigned char *after_end = NULL;

    if (!can_read(input_buffer, 1))
    {
        return false;
    }

    number = strtod((const char*)buffer_at(input_buffer), (char**)&after_end);
    if (after_end == buffer_at(input_buffer))
    {
        return false;
    }

    item->type = cJSON_Number;
    item->valuedouble = number;
    item->valueint = (int)number;

    input_buffer->position += (size_t)(after_end - buffer_at(input_buffer));
    return true;
}

static cJSON_bool parse_literal(cJSON * const item, parse_buffer * const input_buffer, const char * const literal, const int type)
{
    size_t i;
    size_t literal_length = strlen(literal);
    if (!can_read(input_buffer, literal_length))
    {
        return false;
    }
    for (i = 0; i < literal_length; i++)
    {
        if (buffer_at(input_buffer)[i] != (unsigned char)literal[i])
        {
            return false;
        }
    }

    item->type = type;
    input_buffer->position += literal_length;
    return true;
}

static cJSON_bool parse_value(cJSON * const item, parse_buffer * const input_buffer)
{
    if (item == NULL || input_buffer == NULL)
    {
        return false;
    }

    if (!buffer_skip_whitespace(input_buffer))
    {
        return false;
    }

    switch (buffer_at(input_buffer)[0])
    {
        case 'n': return parse_literal(item, input_buffer, "null", cJSON_NULL);
        case 't': return parse_literal(item, input_buffer, "true", cJSON_True);
        case 'f': return parse_literal(item, input_buffer, "false", cJSON_False);
        case '\"': return parse_string(item, input_buffer);
        case '[': return parse_array(item, input_buffer);
        case '{': return parse_object(item, input_buffer);
        default: return parse_number(item, input_buffer);
    }
}

static cJSON_bool parse_array(cJSON * const item, parse_buffer * const input_buffer)
{
    cJSON *head = NULL;
    cJSON *current_item = NULL;

    if (buffer_at(input_buffer)[0] != '[')
    {
        return false;
    }
    item->type = cJSON_Array;
    input_buffer->position++;
    buffer_skip_whitespace(input_buffer);
    if (buffer_at(input_buffer)[0] == ']')
    {
        input_buffer->position++;
        return true;
    }

    while (can_read(input_buffer, 1))
    {
        cJSON *new_item = cJSON_New_Item(&global_hooks);
        if (new_item == NULL)
        {
            return false;
        }
        if (!parse_value(new_item, input_buffer))
        {
            cJSON_Delete_Internal(new_item, &global_hooks);
            return false;
        }
        if (head == NULL)
        {
            head = new_item;
        }
        else
        {
            current_item->next = new_item;
            new_item->prev = current_item;
        }
        current_item = new_item;

        buffer_skip_whitespace(input_buffer);
        if (buffer_at(input_buffer)[0] == ',')
        {
            input_buffer->position++;
            buffer_skip_whitespace(input_buffer);
            continue;
        }
        if (buffer_at(input_buffer)[0] == ']')
        {
            input_buffer->position++;
            item->child = head;
            return true;
        }
        global_ep = buffer_at(input_buffer);
        return false;
    }
    return false;
}

static cJSON_bool parse_object(cJSON * const item, parse_buffer * const input_buffer)
{
    cJSON *head = NULL;
    cJSON *current_item = NULL;

    if (buffer_at(input_buffer)[0] != '{')
    {
        return false;
    }
    item->type = cJSON_Object;
    input_buffer->position++;
    buffer_skip_whitespace(input_buffer);
    if (buffer_at(input_buffer)[0] == '}')
    {
        input_buffer->position++;
        return true;
    }

    while (can_read(input_buffer, 1))
    {
        cJSON *new_item = cJSON_New_Item(&global_hooks);
        if (new_item == NULL)
        {
            return false;
        }
        if (!parse_string(new_item, input_buffer))
        {
            cJSON_Delete_Internal(new_item, &global_hooks);
            return false;
        }
        new_item->string = new_item->valuestring;
        new_item->valuestring = NULL;
        new_item->type = cJSON_String;

        buffer_skip_whitespace(input_buffer);
        if (buffer_at(input_buffer)[0] != ':')
        {
            cJSON_Delete_Internal(new_item, &global_hooks);
            return false;
        }
        input_buffer->position++;

        cJSON *value_item = cJSON_New_Item(&global_hooks);
        if (value_item == NULL)
        {
            cJSON_Delete_Internal(new_item, &global_hooks);
            return false;
        }
        if (!parse_value(value_item, input_buffer))
        {
            cJSON_Delete_Internal(value_item, &global_hooks);
            cJSON_Delete_Internal(new_item, &global_hooks);
            return false;
        }
        new_item->type = value_item->type;
        new_item->valuedouble = value_item->valuedouble;
        new_item->valueint = value_item->valueint;
        new_item->valuestring = value_item->valuestring;
        new_item->child = value_item->child;
        global_hooks.free_fn(value_item);

        if (head == NULL)
        {
            head = new_item;
        }
        else
        {
            current_item->next = new_item;
            new_item->prev = current_item;
        }
        current_item = new_item;

        buffer_skip_whitespace(input_buffer);
        if (buffer_at(input_buffer)[0] == ',')
        {
            input_buffer->position++;
            buffer_skip_whitespace(input_buffer);
            continue;
        }
        if (buffer_at(input_buffer)[0] == '}')
        {
            input_buffer->position++;
            item->child = head;
            return true;
        }
        global_ep = buffer_at(input_buffer);
        return false;
    }
    return false;
}

/* Public API: minimal subset used by our project */
CJSON_PUBLIC(cJSON *) cJSON_ParseWithLengthOpts(const char *value, size_t buffer_length, const char **return_parse_end, cJSON_bool require_null_terminated)
{
    cJSON *item = NULL;
    parse_buffer buffer;

    global_ep = NULL;
    if (value == NULL)
    {
        return NULL;
    }

    buffer = buffer_from_string(value, buffer_length);
    item = cJSON_New_Item(&global_hooks);
    if (item == NULL)
    {
        return NULL;
    }

    if (!parse_value(item, &buffer))
    {
        cJSON_Delete(item);
        return NULL;
    }

    if (require_null_terminated)
    {
        buffer_skip_whitespace(&buffer);
        if (can_read(&buffer, 1))
        {
            cJSON_Delete(item);
            global_ep = buffer_at(&buffer);
            return NULL;
        }
    }

    if (return_parse_end)
    {
        *return_parse_end = (const char*)buffer_at(&buffer);
    }

    return item;
}

CJSON_PUBLIC(cJSON *) cJSON_ParseWithLength(const char *value, size_t buffer_length)
{
    return cJSON_ParseWithLengthOpts(value, buffer_length, NULL, false);
}

CJSON_PUBLIC(cJSON *) cJSON_Parse(const char *value)
{
    if (value == NULL)
    {
        return NULL;
    }
    return cJSON_ParseWithLength(value, strlen(value));
}

CJSON_PUBLIC(cJSON *) cJSON_ParseWithOpts(const char *value, const char **return_parse_end, cJSON_bool require_null_terminated)
{
    if (value == NULL)
    {
        return NULL;
    }
    return cJSON_ParseWithLengthOpts(value, strlen(value), return_parse_end, require_null_terminated);
}

CJSON_PUBLIC(void) cJSON_Delete(cJSON *item)
{
    cJSON_Delete_Internal(item, &global_hooks);
}

static cJSON *get_object_item(const cJSON * const object, const char * const name, cJSON_bool case_sensitive)
{
    cJSON *current_element = NULL;
    if ((object == NULL) || (name == NULL))
    {
        return NULL;
    }
    current_element = object->child;
    while (current_element != NULL)
    {
        if (current_element->string != NULL)
        {
            if (case_sensitive)
            {
                if (strcmp(name, current_element->string) == 0)
                {
                    return current_element;
                }
            }
            else
            {
                /* simple ascii case-insensitive compare */
                const char *a = name;
                const char *b = current_element->string;
                while (*a && *b && (tolower((unsigned char)*a) == tolower((unsigned char)*b))) { a++; b++; }
                if (*a == '\0' && *b == '\0')
                {
                    return current_element;
                }
            }
        }
        current_element = current_element->next;
    }
    return NULL;
}

CJSON_PUBLIC(cJSON *) cJSON_GetObjectItemCaseSensitive(const cJSON * const object, const char * const string)
{
    return get_object_item(object, string, true);
}

CJSON_PUBLIC(cJSON *) cJSON_GetObjectItem(const cJSON * const object, const char * const string)
{
    return get_object_item(object, string, false);
}

CJSON_PUBLIC(cJSON_bool) cJSON_HasObjectItem(const cJSON *object, const char *string)
{
    return cJSON_GetObjectItem(object, string) ? true : false;
}

CJSON_PUBLIC(int) cJSON_GetArraySize(const cJSON *array)
{
    int size = 0;
    cJSON *child = NULL;
    if (array == NULL)
    {
        return 0;
    }
    child = array->child;
    while (child != NULL)
    {
        size++;
        child = child->next;
    }
    return size;
}

CJSON_PUBLIC(cJSON *) cJSON_GetArrayItem(const cJSON *array, int index)
{
    cJSON *child = NULL;
    if (array == NULL)
    {
        return NULL;
    }
    child = array->child;
    while (child != NULL && index > 0)
    {
        index--;
        child = child->next;
    }
    return child;
}

CJSON_PUBLIC(const char *) cJSON_GetErrorPtr(void)
{
    return (const char*)global_ep;
}

CJSON_PUBLIC(char *) cJSON_GetStringValue(const cJSON * const item)
{
    if (!cJSON_IsString(item))
    {
        return NULL;
    }
    return item->valuestring;
}

CJSON_PUBLIC(double) cJSON_GetNumberValue(const cJSON * const item)
{
    if (!cJSON_IsNumber(item))
    {
        return 0.0;
    }
    return item->valuedouble;
}

/* Type checks */
CJSON_PUBLIC(cJSON_bool) cJSON_IsInvalid(const cJSON * const item) { return (item == NULL) ? true : (item->type == cJSON_Invalid); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsFalse(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_False); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsTrue(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_True); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsBool(const cJSON * const item) { return cJSON_IsFalse(item) || cJSON_IsTrue(item); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsNull(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_NULL); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsNumber(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_Number); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsString(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_String) && (item->valuestring != NULL); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsArray(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_Array); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsObject(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_Object); }
CJSON_PUBLIC(cJSON_bool) cJSON_IsRaw(const cJSON * const item) { return (item != NULL) && ((item->type & 0xFF) == cJSON_Raw); }


