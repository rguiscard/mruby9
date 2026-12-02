# examples/rbedit.rb -- a command line reader with editing, history and
# completion.  It reads one line and writes it to stdout; it never executes
# anything.  rc does that: see examples/rbsh.
#
#   mruby9 examples/rbedit.rb         read one line, write it to stdout
#   mruby9 examples/rbedit.rb -d      byte tracer (kept: it is how the console
#                                    was characterised)
#
# Exit status, which is what the rbsh loop keys on:
#
#   0   a line was read (written to stdout), or the line was empty, or ^C was
#       pressed -- in the last two cases nothing is written, so sourcing the
#       empty file is a no-op and the next prompt appears
#   1   end of input (^D) -- the shell should exit
#
# The prompt and all redrawing go to /dev/cons, not to stdout, so redirecting
# stdout captures the command line and nothing else.
#
# What h9's console delivers, measured with -d:
#
#   61            a printable byte
#   0a            Enter, and the console does not re-echo the line
#   7f            Delete
#   03            ^C -- a plain byte, not a note, while rawon is in effect
#   04            ^D
#   1b 5b 41      ESC [ A -- arrow keys arrive as ANSI CSI sequences
#
# That last one is why arrows work here: classic Plan 9 consoles send no
# arrows, h9's does.  An ESC is therefore a prefix: after it we read one byte
# (must be '['), then one more (A up, B down, C right, D left, H home, F end).
# A lone ESC blocks until the next key, which is then re-processed -- there is
# no select/poll to time out with, and ESC has no meaning at a shell prompt.
#
# If a killed process leaves the terminal unusable (raw mode is not restored
# when we are killed), restore it with:  echo rawoff >/dev/consctl
#
# Redrawing uses only \r, spaces and \b: no ANSI, so it works on any console.

PROMPT = "; "
CONT = "> "            # prompt for a continued line
HISTMAX = 200
HISTFILE = "rbedit.history"    # under $home/lib: Plan 9 has no dotfile habit
LISTMAX = 40           # more candidates than this are counted, not printed

NAMES = {
  0x03 => "^C", 0x04 => "^D", 0x08 => "^H", 0x09 => "TAB", 0x0a => "LF",
  0x0d => "CR", 0x15 => "^U", 0x17 => "^W", 0x1b => "ESC", 0x7f => "DEL",
}

#
# Editor: the state machine.  Bytes in, line out.  No console, no IO, so the
# whole thing can be driven from a test (see rbedit_test.rb).
#
class Editor
  attr_reader :cursor, :done, :aborted, :eof, :listing

  def initialize(history = [])
    @history = history
    @buf = []              # the line, as bytes: sidesteps UTF-8 vs byte index
    @cursor = 0
    @done = false
    @aborted = false
    @eof = false
    @esc = 0               # 0 normal, 1 after ESC, 2 after ESC [
    @histidx = @history.length
    @saved = []            # the line being edited, stashed when browsing history
    @listing = []          # candidates for the display layer to print
  end

  # The display layer prints this, then redraws the line.
  def take_listing
    l = @listing
    @listing = []
    l
  end

  def line
    @buf.pack("C*")
  end

  def feed(c)
    if @esc == 1
      @esc = 0
      if c == 0x5b
        @esc = 2
      else
        feed(c)            # not a sequence: ESC meant nothing, re-process c
      end
      return
    end
    if @esc == 2
      @esc = 0
      case c
      when 0x41 then hist_prev
      when 0x42 then hist_next
      when 0x43 then right
      when 0x44 then left
      when 0x48 then home
      when 0x46 then to_end
      end
      return
    end
    case c
    when 0x1b then @esc = 1
    when 0x0a, 0x0d then @done = true
    when 0x03 then @aborted = true; @done = true
    when 0x04
      if @buf.length == 0
        @eof = true; @done = true
      else
        del_at
      end
    when 0x7f, 0x08 then del_before
    when 0x01 then home
    when 0x05 then to_end
    when 0x02 then left
    when 0x06 then right
    when 0x0b then kill_to_end
    when 0x15 then kill_line
    when 0x17 then kill_word
    when 0x09 then complete
    else
      insert(c) if c >= 0x20
    end
  end

  def eof!
    @eof = true
    @done = true
  end

  # What readline() keys on: :line, :empty, :interrupt or :eof.
  def outcome
    return :eof if @eof
    return :interrupt if @aborted
    return :empty if line.strip == ""
    :line
  end

  # --- editing ---------------------------------------------------------

  def insert(c)
    @buf.insert(@cursor, c)
    @cursor += 1
  end

  def del_before
    return if @cursor == 0
    @buf.delete_at(@cursor - 1)
    @cursor -= 1
  end

  def del_at
    return if @cursor >= @buf.length
    @buf.delete_at(@cursor)
  end

  def left
    @cursor -= 1 if @cursor > 0
  end

  def right
    @cursor += 1 if @cursor < @buf.length
  end

  def home
    @cursor = 0
  end

  def to_end
    @cursor = @buf.length
  end

  def kill_to_end
    @buf = @buf[0, @cursor]
  end

  def kill_line
    @buf = []
    @cursor = 0
  end

  def kill_word
    i = @cursor
    i -= 1 while i > 0 && @buf[i - 1] == 0x20
    i -= 1 while i > 0 && @buf[i - 1] != 0x20
    @buf = @buf[0, i] + @buf[@cursor, @buf.length - @cursor]
    @cursor = i
  end

  # --- history ---------------------------------------------------------

  def hist_prev
    return if @history.length == 0
    if @histidx == @history.length
      @saved = @buf.dup          # dup: insert() mutates @buf in place
    end
    return if @histidx == 0
    @histidx -= 1
    @buf = @history[@histidx].unpack("C*")
    @cursor = @buf.length
  end

  def hist_next
    return if @histidx >= @history.length
    @histidx += 1
    if @histidx == @history.length
      @buf = @saved.dup
    else
      @buf = @history[@histidx].unpack("C*")
    end
    @cursor = @buf.length
  end

  # --- completion ------------------------------------------------------

  def complete
    i = @cursor
    i -= 1 while i > 0 && @buf[i - 1] != 0x20
    word = @buf[i, @cursor - i].pack("C*")
    # a word containing a / is a path even when it is the first word, so
    # "/dev/con" completes as a file, not as a command in $path
    first = (i == 0) && !word.include?("/")
    cands = candidates(word, first)
    return if cands.length == 0
    if cands.length == 1
      rep = cands[0]
      if first
        rep += " "                     # command: a space, we are done
      else
        rep += File.directory?(rep) ? "/" : " "
      end
      replace_word(i, rep)
    else
      pre = common_prefix(cands)
      if pre.length > word.length
        replace_word(i, pre)           # first tab: extend as far as possible
      else
        @listing = cands               # second tab: no progress, show them
      end
    end
  end

  def candidates(word, first)
    out = []
    if first
      path_dirs.each do |d|
        begin
          names = Dir.entries(d)
        rescue
          names = []
        end
        names.each { |n| out << n if n.start_with?(word) }
      end
      ["cd", "exit"].each { |b| out << b if b.start_with?(word) }
    else
      dir, base = split_word(word)
      begin
        names = Dir.entries(dir)
      rescue
        names = []
      end
      names.each do |n|
        out << (dir == "." ? n : join(dir, n)) if n.start_with?(base)
      end
    end
    out.uniq.sort
  end

  def split_word(w)
    i = w.rindex("/")
    return [".", w] if i.nil?
    return ["/", w[1, w.length - 1]] if i == 0
    [w[0, i], w[i + 1, w.length - i - 1]]
  end

  def join(dir, name)
    return dir + name if dir.end_with?("/")
    dir + "/" + name
  end

  def common_prefix(list)
    pre = list[0]
    list.each do |s|
      i = 0
      i += 1 while i < pre.length && i < s.length && pre[i] == s[i]
      pre = pre[0, i]
      break if pre.length == 0
    end
    pre
  end

  def replace_word(i, rep)
    tail = @buf[@cursor, @buf.length - @cursor]
    @buf = @buf[0, i] + rep.unpack("C*") + tail
    @cursor = i + rep.length
  end

  def path_dirs
    dirs = env("path")
    return ["/bin"] if dirs.nil? || dirs == ""
    dirs.split(" ")
  end
end

# Does rc still want input?  True for an unclosed '{', an unclosed '...', and
# a trailing backslash.  rc joins backslash-newline itself (lex.c:getnext), so
# this only decides when to keep reading; the joining is rc's job, and so is
# telling us the line was malformed.
def incomplete(s)
  depth = 0
  i = 0
  n = s.length
  while i < n
    c = s[i]
    if c == "'"
      j = s.index("'", i + 1)
      return true if j.nil?
      i = j + 1
    elsif c == "#"
      j = s.index("\n", i)
      i = j.nil? ? n : j + 1
    else
      depth += 1 if c == "{"
      depth -= 1 if c == "}"
      i += 1
    end
  end
  return true if depth > 0
  s.end_with?("\\")
end

# --- environment and history files ---------------------------------------

def env(name)
  p = "/env/" + name
  return nil unless File.exist?(p)
  s = File.read(p)
  s.nil? ? nil : s.strip
end

# Array variables in /env are NUL separated words with a trailing NUL, so
# $prompt=('% ' '\t') reads back as two words.  Ruby's split drops the
# trailing empty field for us.
def envlist(name)
  p = "/env/" + name
  return [] unless File.exist?(p)
  s = File.read(p)
  s.nil? ? [] : s.split("\0")
end

# rc's $prompt is (primary continuation): the second word is what it prints
# while a construct is still open, usually a tab.  Fall back to our own
# prompts when it is unset or empty.
def split_prompt(w)
  first = (w.length > 0 && w[0] != "") ? w[0] : PROMPT
  cont = (w.length > 1 && w[1] != "") ? w[1] : CONT
  [first, cont]
end

def hist_path
  home = env("home")
  home = Dir.pwd if home.nil?
  home + "/lib/" + HISTFILE
end

def history_load
  p = hist_path
  return [] unless File.exist?(p)
  begin
    File.read(p).split("\n")
  rescue
    []
  end
end

def history_save(hist)
  p = hist_path
  i = p.rindex("/")
  if i != nil && i > 0
    d = p[0, i]
    begin
      Dir.mkdir(d) unless File.exist?(d)
    rescue
    end
  end
  begin
    File.write(p, hist.join("\n") + "\n")
  rescue
  end
end

# --- the console loop ----------------------------------------------------

# Draw the line and leave the cursor where the editor says it is.  Two writes,
# no \b and no ANSI: the first paints the whole line (plus padding to erase
# whatever a previous, longer line left behind), the second repaints the
# prompt and the part of the line before the cursor, which puts the cursor in
# the right column by construction.
# Candidates are printed space separated and left to wrap: the console decides
# the width, and asking it (/dev/wctl) is not worth the parsing.  A huge list
# (a tab on an empty line would match every command in $path) is counted
# instead of printed.
def format_list(lst)
  return lst.length.to_s + " candidates" if lst.length > LISTMAX
  lst.join(" ")
end

def draw(out, ed, pad, fresh, prompt)
  pad = 0 if fresh
  s = prompt + ed.line
  n = s.length
  width = n > pad ? n : pad
  out.write("\r" + s)
  out.write(" " * (width - n)) if width > n
  out.write("\r" + prompt + ed.line[0, ed.cursor])
  width
end

# Read one command from the console, continuing while rc would still want
# input (see incomplete()).  Returns the exit status for rbsh: 0 when there is
# something to run (or nothing to run), 1 at end of input.
def readline
  inp = IO.open("/dev/cons", "r")
  out = IO.open("/dev/cons", "w")
  ctl = IO.open("/dev/consctl", "w")
  hist = history_load
  ctl.write("rawon")
  text = ""
  pr = split_prompt(envlist("prompt"))
  prompt = pr[0]
  cont = pr[1]
  eof = false
  begin
    loop do
      ed = Editor.new(hist)
      pad = draw(out, ed, 0, true, prompt)
      until ed.done
        b = inp.read(1)
        if b.nil?
          ed.eof!
          break
        end
        ed.feed(b.getbyte(0))
        lst = ed.take_listing
        if lst.length > 0
          out.write("\n" + format_list(lst) + "\n")
          pad = draw(out, ed, 0, true, prompt)
        else
          pad = draw(out, ed, pad, false, prompt)
        end
      end
      out.write("\n")
      if ed.outcome == :eof
        eof = true
        text = ""
        break
      end
      if ed.outcome == :interrupt
        text = ""               # ^C abandons the whole construct
        break
      end
      text = (text == "") ? ed.line : text + "\n" + ed.line
      break unless incomplete(text)
      prompt = cont
    end
    if !eof && text != ""
      if !text.include?("\n")      # the history file is line based
        hist << text
        hist.shift while hist.length > HISTMAX
        history_save(hist)
      end
      $stdout.write(text + "\n")
    end
  ensure
    ctl.write("rawoff")
    ctl.close
  end
  eof ? 1 : 0
end

# --- byte tracer (step 1) ------------------------------------------------

def show(c)
  h = sprintf("%02x", c)
  if c == 0x20
    name = "SP"
  elsif c > 0x20 && c < 0x7f
    name = sprintf("'%c'", c)
  else
    name = NAMES[c] || ""
  end
  return "[#{h}]" if name == ""
  "[#{h} #{name}]"
end

def trace
  inp = IO.open("/dev/cons", "r")
  out = IO.open("/dev/cons", "w")
  ctl = IO.open("/dev/consctl", "w")
  ctl.write("rawon")
  out.write("rbedit -d: raw mode on; type keys, ^D to quit\n")
  begin
    loop do
      b = inp.read(1)
      if b.nil?
        out.write("[eof]\n")
        break
      end
      c = b.getbyte(0)
      out.write(show(c))
      out.write("\n") if c == 0x0a
      break if c == 0x04
    end
  ensure
    ctl.write("rawoff")
    ctl.close
    out.write("\nraw mode off\n")
  end
end

def rbedit_main
  if ARGV[0] == "-d"
    trace
  elsif ARGV[0].nil?
    exit(readline)
  else
    $stderr.puts "usage: mruby9 examples/rbedit.rb [-d]"
    exit(1)
  end
end

rbedit_main unless $RBEDIT_TEST
