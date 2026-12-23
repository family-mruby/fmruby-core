/* paot_rt.h's picture of mrb_value against mruby's own headers. Compiled, not
 * run: MRB_NO_BOXING and MRB_INT64 as in the VM the generated code is for. */
#include <mruby.h>
#include <mruby/value.h>

#include "paot_rt.h"

_Static_assert(sizeof(mrb_value) == sizeof(paot_val), "size of a value");
_Static_assert(offsetof(mrb_value, value) == offsetof(paot_val, v), "place of the content");
_Static_assert(offsetof(mrb_value, tt) == offsetof(paot_val, tt), "place of the type");
_Static_assert(sizeof(((mrb_value *)0)->tt) == sizeof(((paot_val *)0)->tt), "size of the type");
_Static_assert(sizeof(mrb_int) == 8 && sizeof(mrb_float) == 8, "MRB_INT64 and double");
_Static_assert(PAOT_TT_FALSE == (int)MRB_TT_FALSE && PAOT_TT_TRUE == (int)MRB_TT_TRUE, "booleans");
_Static_assert(PAOT_TT_FLOAT == (int)MRB_TT_FLOAT, "Float");
_Static_assert(PAOT_TT_INTEGER == (int)MRB_TT_INTEGER, "Integer");
