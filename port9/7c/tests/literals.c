/*
 * literals.c -- test the compound-literal patch to 7c.
 *
 * Build with the patched compiler and run it inside h9:
 *
 *	cd port9/7c/tests && mk && ./literals
 *
 * Each check is a case that stock kencc cannot compile (or would miscompile):
 * designated initializers, nested braces, zero braces, short lists, and
 * bitfield members.  The positional cases are the baseline: they must keep
 * working exactly as before.
 */
#include <u.h>
#include <libc.h>

typedef struct Loc {
	int start;
	int len;
} Loc;

typedef struct Base {
	int type;
	int flags;
	Loc loc;
	int id;
} Base;

typedef struct Node {
	Base base;
	char *name;
	int kind;
	unsigned int bits_a: 30;
	unsigned int bits_b: 2;
} Node;

typedef struct Small {
	int a;
	int b;
	int c;
} Small;

typedef struct Inner {
	int x;
	int y;
} Inner;

typedef struct Outer {
	int a;
	Inner in;
} Outer;

/* 8-byte members: the crashing literal's first member is a size_t */
typedef struct Wide {
	usize len;
	uvlong val;
	int tag;
} Wide;

/* prism node constructor shape: *node = (T){ .base = {...}, .body = param } */
typedef struct MkBase {
	int type;
	int flags;
} MkBase;

typedef struct MkList {
	int size;
	int capa;
	int *nodes;
} MkList;

typedef struct MkNode {
	MkBase base;
	MkList body;
} MkNode;

static MkNode *
mknode(MkNode *node, MkBase base, MkList body)
{
	*node = (MkNode){ .base = { .type = base.type, .flags = base.flags }, .body = body };
	return node;
}

static int failures;

static void
check(char *what, int got, int want)
{
	if(got != want) {
		print("FAIL %-24s got %d want %d\n", what, got, want);
		failures++;
	} else
		print("ok   %-24s %d\n", what, got);
}

static Small
make_small(void)
{
	return (Small){ .a = 1, .b = 2, .c = 3 };
}

/* prism takes the address of a compound literal: &((pm_token_t){...}) */
static int
fptr(Small *p)
{
	return p->b;
}

static int
faddr(void)
{
	Small *p;

	p = &(Small){ .a = 42, .b = 43, .c = 44 };
	return p->a + p->c;
}

void
main(void)
{
	Small s, p;
	Node n;

	/* positional: the baseline, must be unchanged */
	p = (Small){ 4, 5, 6 };
	check("positional.a", p.a, 4);
	check("positional.b", p.b, 5);
	check("positional.c", p.c, 6);

	/* designated, in member order */
	s = (Small){ .a = 10, .b = 20, .c = 30 };
	check("designated.a", s.a, 10);
	check("designated.b", s.b, 20);
	check("designated.c", s.c, 30);

	/* designated, out of order */
	s = (Small){ .c = 31, .a = 11 };
	check("reorder.a", s.a, 11);
	check("reorder.b (zero)", s.b, 0);
	check("reorder.c", s.c, 31);

	/* designated with a gap */
	s = (Small){ .a = 1, .c = 3 };
	check("gap.a", s.a, 1);
	check("gap.b (zero)", s.b, 0);
	check("gap.c", s.c, 3);

	/* short positional list: C zero-fills the rest */
	s = (Small){ 7 };
	check("short.a", s.a, 7);
	check("short.b (zero)", s.b, 0);
	check("short.c (zero)", s.c, 0);

	/* expression context */
	s = make_small();
	check("return.a", s.a, 1);
	check("return.c", s.c, 3);

	/* address of a compound literal */
	check("addr.of", faddr(), 86);
	check("addr.arg", fptr(&(Small){ .b = 7 }), 7);

	/* nested designator: .in.x = 10 (prism: .as.heredoc = {...}) */
	{
		Outer o;

		o = (Outer){ .a = 1, .in.x = 10, .in.y = 20 };
		check("nested.desig.a", o.a, 1);
		check("nested.desig.x", o.in.x, 10);
		check("nested.desig.y", o.in.y, 20);
	}

	/* 8-byte members */
	{
		Wide w;

		w = (Wide){ .len = 42, .val = 99, .tag = 7 };
		check("wide.len", (int)w.len, 42);
		check("wide.val", (int)w.val, 99);
		check("wide.tag", w.tag, 7);

		w = (Wide){ 5, 6 };
		check("wide2.len", (int)w.len, 5);
		check("wide2.val", (int)w.val, 6);
		check("wide2.tag (zero)", w.tag, 0);
	}

	/* prism node-constructor shape, destination through a pointer */
	{
		MkNode *n;

		n = malloc(sizeof *n);
		mknode(n, (MkBase){ .type = 1, .flags = 2 },
			(MkList){ .size = 3, .capa = 4, .nodes = 0 });
		check("mknode.type", n->base.type, 1);
		check("mknode.flags", n->base.flags, 2);
		check("mknode.size", n->body.size, 3);
		check("mknode.capa", n->body.capa, 4);
		free(n);
	}

	/* nested brace initializer: the prism node-constructor shape */
	n = (Node){
		.base = { .type = 5, .flags = 6, .loc = { .start = 1, .len = 2 }, .id = 7 },
		.name = "x",
		.kind = 3
	};
	check("nested.base.type", n.base.type, 5);
	check("nested.base.flags", n.base.flags, 6);
	check("nested.base.loc.start", n.base.loc.start, 1);
	check("nested.base.loc.len", n.base.loc.len, 2);
	check("nested.base.id", n.base.id, 7);
	check("nested.name[0]", n.name[0], 'x');
	check("nested.kind", n.kind, 3);

	/* zero brace for a struct member */
	n = (Node){ .base = { 0 }, .kind = 9 };
	check("zerobrace.type", n.base.type, 0);
	check("zerobrace.loc.start", n.base.loc.start, 0);
	check("zerobrace.loc.len", n.base.loc.len, 0);
	check("zerobrace.kind", n.kind, 9);

	/* bitfields: the second store must not clobber the first */
	n = (Node){ .base = { .type = 1 }, .bits_a = 123, .bits_b = 2 };
	check("bitfield.a", n.bits_a, 123);
	check("bitfield.b", n.bits_b, 2);

	n = (Node){ .base = { .type = 1 }, .bits_b = 3, .bits_a = 456 };
	check("bitfield2.a", n.bits_a, 456);
	check("bitfield2.b", n.bits_b, 3);

	/* a bitfield with a gap: .a must be zeroed, .b set */
	n = (Node){ .base = { .type = 1 }, .bits_b = 3 };
	check("bitgap.a (zero)", n.bits_a, 0);
	check("bitgap.b", n.bits_b, 3);

	if(failures) {
		print("%d failure(s)\n", failures);
		exits("fail");
	}
	print("all ok\n");
	exits(0);
}
