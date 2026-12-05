/*
 * port9/json9.c -- JSON for mruby, on top of 9front's libjson.
 *
 * This is not an upstream mruby gem.  It is the same kind of port layer as
 * io9.c and time9.c: 9front already has a small, tested JSON parser
 * (/sys/src/libjson), and mruby's gem set has no JSON gem.  The binding is
 * deliberately tiny:
 *
 *	JSON.parse(string)	-> Hash, Array, String, Integer, Float, true,
 *				   false or nil
 *
 * libjson keeps numbers as doubles.  Values that are integral and fit in
 * the 32-bit range become Integers, so Open-Meteo's weathercode and
 * timestamps stay integers; everything else becomes a Float.
 *
 * Call mrb9_json_init() after mrb_open(), next to the other port
 * initialisers.  The error class is JSON::ParserError.
 */
#include <u.h>
#include <libc.h>
#include <json.h>
#include "mruby.h"
#include "port9.h"

static struct RClass *json_module;
static struct RClass *json_parser_error;

/*
 * JSON number to mruby.  libjson stores every number as a double, so the
 * lexical form is already lost.  Keep small integral values as Integers;
 * this is what Ruby's JSON.parse would do for "1" and "200", and it makes
 * weathercode/timestamps convenient.  Anything outside the safe 32-bit
 * range stays a Float.
 */
static mrb_value
json_number(mrb_state *mrb, double d)
{
	if(d >= -2147483648.0 && d <= 2147483647.0 && (double)(mrb_int)d == d)
		return mrb_int_value(mrb, (mrb_int)d);
	return mrb_float_value(mrb, d);
}

static mrb_value
json_to_mrb(mrb_state *mrb, JSON *j)
{
	JSONEl *e;
	mrb_value v, key;

	if(j == NULL)
		return mrb_nil_value();

	switch(j->t){
	case JSONNull:
		return mrb_nil_value();
	case JSONBool:
		return mrb_bool_value(j->n != 0);
	case JSONNumber:
		return json_number(mrb, j->n);
	case JSONString:
		return mrb_str_new_cstr(mrb, j->s != NULL ? j->s : "");
	case JSONArray:
		v = mrb_ary_new(mrb);
		for(e = j->first; e != NULL; e = e->next)
			mrb_ary_push(mrb, v, json_to_mrb(mrb, e->val));
		return v;
	case JSONObject:
		v = mrb_hash_new(mrb);
		for(e = j->first; e != NULL; e = e->next){
			key = mrb_str_new_cstr(mrb, e->name != NULL ? e->name : "");
			mrb_hash_set(mrb, v, key, json_to_mrb(mrb, e->val));
		}
		return v;
	default:
		return mrb_nil_value();
	}
}

static mrb_value
json_s_parse(mrb_state *mrb, mrb_value self)
{
	mrb_value str, v;
	char *src, *buf, err[ERRMAX];
	long n;
	JSON *j;

	USED(self);
	mrb_get_args(mrb, "S", &str);
	src = mrb_str_to_cstr(mrb, str);

	/*
	 * libjson's literal lexer checks t >= l->buf + l->slen before it has
	 * seen the terminator, so a top-level "null", "true" or "false" that
	 * is the whole input is rejected as "literal too long".  One trailing
	 * space gives the lexer room; jsonparse's trailing-data check skips
	 * whitespace, so this changes nothing else.
	 */
	n = strlen(src);
	if((buf = malloc(n + 2)) == NULL)
		mrb_raise(mrb, E_RUNTIME_ERROR, "JSON.parse: out of memory");
	memmove(buf, src, n);
	buf[n] = ' ';
	buf[n + 1] = 0;

	werrstr("");
	j = jsonparse(buf);
	free(buf);
	if(j == NULL){
		errstr(err, sizeof err);
		if(err[0] == 0)
			snprint(err, sizeof err, "invalid JSON");
		mrb_raise(mrb, json_parser_error, err);
	}
	v = json_to_mrb(mrb, j);
	jsonfree(j);
	return v;
}

void
mrb9_json_init(mrb_state *mrb)
{
	json_module = mrb_define_module(mrb, "JSON");
	json_parser_error = mrb_define_class_under(mrb, json_module, "ParserError",
		E_STANDARD_ERROR);
	mrb_define_module_function(mrb, json_module, "parse", json_s_parse,
		MRB_ARGS_REQ(1));
}
