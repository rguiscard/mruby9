/*
 * port9/include/mruby9.h -- workaround for mruby.c's bigint section.
 *
 * The bigint forward declarations in mruby.c sit in the wrong preprocessor
 * branch:
 *
 *     83151 #if MRB_BIGINT_POOL_SIZE == 0
 *     83152     #define mpz_ctx_t mrb_state        ...
 *     83158 #else
 *     ...
 *     83199     /* Forward declarations *\/
 *     83200     static void mpz_mul_2exp(mpz_ctx_t *ctx, ...);
 *     83204     static void mpz_mul(mpz_ctx_t *ctx, ...);
 *
 * so compiling with MRB_BIGINT_POOL_SIZE=0 drops them, and the calls that
 * precede the definitions (e.g. mruby.c:85385 -> mpz_mul at :85440) become
 * implicit `int' declarations.  kencc then reports
 *
 *     external redeclaration of: mpz_mul
 *         STATIC FUNC(...) VOID   (the definition)
 *         GLOBL FUNC INT          (the implicit declaration)
 *
 * We cannot use the pool path instead: its MPZ_CTX_INIT macro needs a
 * compound literal with designated initialisers, and kencc's tcom()
 * (cmd/cc/com.c:81) has no case for OELEM ->
 *     unknown op in type complex: ELEM
 *
 * So: re-declare the five functions here, K&R style (empty parameter list,
 * return type void).  A later `static void f(mrb_state *ctx, ...)' definition
 * is then compatible -- kencc only warns "function args not checked", which
 * -B suppresses -- and the linkage stays static, so there is no external
 * redeclaration.
 *
 * Only mruby.c may see these declarations, hence MRB9_BIGINT_FWD (set for
 * that one compile in the mkfile): a `static' declaration with no definition
 * in another translation unit would be pointless.
 */
#ifdef MRB9_BIGINT_FWD

static void mpz_mul_2exp();
static void mpz_div_2exp();
static void mpz_mod_2exp();
static void mpz_set_int();
static void mpz_mul();

#endif
