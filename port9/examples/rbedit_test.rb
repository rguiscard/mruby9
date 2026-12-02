# examples/rbedit_test.rb -- tests for the editor state machine in rbedit.rb
#
#   cd port9 && mruby9 examples/rbedit_test.rb
#
# No console is touched: bytes are fed straight into Editor, so this runs in a
# plain harness.  What it does not cover is the redraw loop (draw/repl) -- that
# needs a terminal and is checked by hand with `mruby9 examples/rbedit.rb`.

$RBEDIT_TEST = true
eval(File.read("examples/rbedit.rb"))

$fail = 0

def feed(ed, s)
  s.unpack("C*").each { |c| ed.feed(c) }
  ed
end

def ed(line = "", hist = [])
  feed(Editor.new(hist), line)
end

def check(name, got, want)
  if got == want
    puts "ok   " + name
  else
    puts "FAIL " + name + ": got #{got.inspect}, want #{want.inspect}"
    $fail += 1
  end
end

# --- typing and deleting ---
e = ed("abc")
check("type", e.line, "abc")
check("cursor follows typing", e.cursor, 3)

check("delete (DEL)", ed("abc\x7f").line, "ab")
check("delete (^H)", ed("abc\x08").line, "ab")
check("delete at start is a no-op", ed("\x7f").line, "")

# --- cursor movement ---
check("^A then insert", ed("abc\x01X").line, "Xabc")
check("^A ^E then insert", ed("abc\x01\x05Y").line, "abcY")
check("arrow left then insert", ed("abc\x1b[D\x1b[DX").line, "aXbc")
check("arrow right", ed("abc\x1b[D\x1b[D\x1b[CX").line, "abXc")
check("cursor does not pass the ends", ed("ab\x1b[D\x1b[D\x1b[D").cursor, 0)
check("arrow right stops at end", ed("ab\x1b[C\x1b[C\x1b[C").cursor, 2)

# --- killing ---
check("^U kills the line", ed("abc def\x15").line, "")
check("^K kills to end", ed("abcdef\x01\x06\x06\x0b").line, "ab")
check("^W kills a word", ed("foo bar\x17").line, "foo ")
check("^W kills trailing space and word", ed("foo bar   \x17").line, "foo ")
check("^D deletes under the cursor", ed("ab\x01\x04").line, "b")

# --- history ---
h = ["ls -l", "cd /tmp"]
e = ed("xx", h)
feed(e, "\x1b[A")
check("history up", e.line, "cd /tmp")
feed(e, "\x1b[A")
check("history up again", e.line, "ls -l")
feed(e, "\x1b[A")
check("history stops at oldest", e.line, "ls -l")
feed(e, "\x1b[B")
check("history down", e.line, "cd /tmp")
feed(e, "\x1b[B")
check("history down returns the edited line", e.line, "xx")
feed(e, "\x1b[B")
check("history down stops at the end", e.line, "xx")
check("history up with empty history", ed("ab\x1b[A").line, "ab")

# --- completion ---
# /dev/cons and /dev/consctl are the stable pair for the common-prefix case,
# /dev/null for the unique case.  Absolute paths, so cwd does not matter.
e = ed("/dev/con")
feed(e, "\t")
check("complete: common prefix", e.line, "/dev/cons")

e = ed("/dev/nul")
feed(e, "\t")
check("complete: unique file gets a space", e.line, "/dev/null ")

e = ed("/dev/zzz")
feed(e, "\t")
check("complete: no match leaves the word", e.line, "/dev/zzz")

e = ed("/de")
feed(e, "\t")
check("complete: directory gets a slash", e.line, "/dev/")

# The branch rule, asserted directly: a word with a / is a path even in first
# position.  Getting this wrong made every path completion come back empty.
e = Editor.new([])
check("candidates: path branch", e.candidates("/dev/con", false), ["/dev/cons", "/dev/consctl"])
check("candidates: no command starts with a slash", e.candidates("/dev/con", true).length, 0)
check("candidates: builtin cd is offered", e.candidates("cd", true).include?("cd"), true)

# --- terminators ---
e = ed("ls\n")
check("Enter finishes the line", e.done, true)
check("Enter keeps the line", e.line, "ls")
check("Enter is not an abort", e.aborted, false)

e = ed("abc\x03")
check("^C aborts", e.aborted, true)
check("^C is not eof", e.eof, false)

e = ed("\x04")
check("^D on an empty line is eof", e.eof, true)
check("^D on an empty line finishes", e.done, true)

e = ed("ab\x04")
check("^D on a line is not eof", e.eof, false)

# --- a lone ESC is ignored, the next key survives ---
check("ESC then a letter keeps the letter", ed("a\x1bb").line, "ab")
check("ESC [ then an unknown key is ignored", ed("a\x1b[Zb").line, "ab")

# --- outcomes (what the rbsh loop keys on) ---
check("outcome: a line", ed("ls\n").outcome, :line)
check("outcome: empty line", ed("\n").outcome, :empty)
check("outcome: spaces only", ed("   \n").outcome, :empty)
check("outcome: ^C runs nothing", ed("abc\x03").outcome, :interrupt)
check("outcome: ^D ends the shell", ed("\x04").outcome, :eof)

# --- when does rc want more input? ---
check("incomplete: plain line", incomplete("ls -l"), false)
check("incomplete: trailing backslash", incomplete("ls -l \\"), true)
check("incomplete: backslash then space", incomplete("ls -l \\ "), false)
check("incomplete: open brace", incomplete("for(i in a b){"), true)
check("incomplete: closed brace", incomplete("for(i in a b){echo $i}"), false)
check("incomplete: nested braces", incomplete("if(test -e x){{echo hi}"), true)
check("incomplete: open quote", incomplete("echo 'abc"), true)
check("incomplete: closed quote", incomplete("echo 'abc'"), false)
check("incomplete: brace inside quotes", incomplete("echo '}'"), false)
check("incomplete: backslash inside quotes", incomplete("echo 'a\\'"), false)
check("incomplete: brace in a comment", incomplete("echo hi # {"), false)
check("incomplete: multiline block", incomplete("fn f {\n\techo hi\n"), true)
check("incomplete: completed block", incomplete("fn f {\n\techo hi\n}"), false)

# --- completion listing ---
e = ed("/dev/con")
feed(e, "\t")
check("first tab extends", e.line, "/dev/cons")
check("first tab does not list", e.listing.length, 0)
feed(e, "\t")
check("second tab lists", e.listing, ["/dev/cons", "/dev/consctl"])
check("take_listing hands them over", e.take_listing, ["/dev/cons", "/dev/consctl"])
check("listing is cleared after take", e.listing.length, 0)
check("listing leaves the line alone", e.line, "/dev/cons")

check("format: a few", format_list(["a", "b"]), "a b")
many = []
60.times { |i| many << "c" + i.to_s }
check("format: too many", format_list(many), "60 candidates")

# --- $prompt ---
check("prompt: rc's two words", split_prompt(["% ", "\t"]), ["% ", "\t"])
check("prompt: unset falls back", split_prompt([]), [PROMPT, CONT])
check("prompt: one word keeps our continuation", split_prompt(["$ "]), ["$ ", CONT])
check("prompt: empty first word falls back", split_prompt(["", "\t"]), [PROMPT, "\t"])
check("prompt: empty continuation falls back", split_prompt(["% ", ""]), ["% ", CONT])

if $fail == 0
  puts "all ok"
else
  puts "#{$fail} failed"
  exit(1)
end
