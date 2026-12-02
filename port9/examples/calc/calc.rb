# calc.rb -- the calculator: a display and keys, built as files.
#
#	./calc			live: click the keys, the display updates
#
# ARGV[0] is the mount point of the app's uitree (or $ui, under uxkit).
# Nothing here is a binding: a control is a directory under win/main, a
# property is a file in it, a command is a line written to its ctl file,
# and a click is a line read from its events file. libux serves that tree
# and draws it; this builds the keys and does the arithmetic.

app = ARGV[0]
app = File.read("/env/ui").chomp if app.nil?
if app.nil? || app.empty?
  $stderr.puts("usage: mruby9 calc.rb MOUNTPOINT")
  exit(1)
end
win = app + "/win/main"

def get(path)
  File.read(path).chomp
end

def put(path, text)
  File.write(path, text)
end

def say(s)
  $stderr.puts("calc: " + s)
end

# An event file has no end, so a line is read a byte at a time: read with
# no argument waits for end of file, which never comes.
def getline(io)
  line = ""
  loop do
    c = io.read(1)
    return nil if c.nil?
    line += c
    return line if c == "\n"
  end
end

# a op b; nil is division by zero
def apply(a, b, op)
  case op
  when "+" then a + b
  when "-" then a - b
  when "*" then a * b
  when "/" then b == 0 ? nil : a / b
  else b
  end
end

# a number as the display shows it: 15, not 15.0; otherwise 12 digits
def fmt(v)
  i = v.to_i
  return i.to_s if v == i
  sprintf("%.12g", v)
end

# keys as cells: ID, label, column, row, how many columns, how many rows.
# The desk accessory's arrangement, with = tall in the last column and 0 wide.
CELLW = 48
CELLH = 36
X0 = 12
Y0 = 56
DX = 56
DY = 44

KEYS = [
  ["c",   "C", 0, 0, 1, 1], ["neg", "±", 1, 0, 1, 1],
  ["div", "÷", 2, 0, 1, 1], ["mul", "×", 3, 0, 1, 1],
  ["d7",  "7", 0, 1, 1, 1], ["d8",  "8", 1, 1, 1, 1],
  ["d9",  "9", 2, 1, 1, 1], ["sub", "−", 3, 1, 1, 1],
  ["d4",  "4", 0, 2, 1, 1], ["d5",  "5", 1, 2, 1, 1],
  ["d6",  "6", 2, 2, 1, 1], ["add", "+", 3, 2, 1, 1],
  ["d1",  "1", 0, 3, 1, 1], ["d2",  "2", 1, 3, 1, 1],
  ["d3",  "3", 2, 3, 1, 1], ["eq",  "=", 3, 3, 1, 2],
  ["d0",  "0", 0, 4, 2, 1], ["dot", ".", 2, 4, 1, 1],
]

OPS = { "add" => "+", "sub" => "-", "mul" => "*", "div" => "/" }

def style(col, row, cols, rows)
  w = cols * CELLW + (cols - 1) * (DX - CELLW)
  h = rows * CELLH + (rows - 1) * (DY - CELLH)
  "absolute left=" + (X0 + DX * col).to_s +
    " top=" + (Y0 + DY * row).to_s +
    " w=" + w.to_s + " h=" + h.to_s
end

# The whole window in one write. The first line is the window's root, the
# rest are its children, two spaces deeper. Paths here are relative to the
# app root, where the write goes.
doc = "tree win/main <<END\n"
doc += "div main\n"
doc += "  input display value=0 readonly : absolute left=12 top=12 w=216 h=32\n"
KEYS.each { |k|
  doc += "  button " + k[0] + " label=" + k[1] + " : " +
         style(k[2], k[3], k[4], k[5]) + "\n"
}
doc += "END\n"

say("version " + get(app + "/version"))
begin
  put(app + "/ctl", "window main title=Calculator\n")
  put(app + "/ctl", doc)
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

# the calculator: acc op cur, and the string the display shows
acc = 0.0
cur = "0"
op = nil
fresh = true
err = false

say("click a key")
ev = IO.open(win + "/events")
say("listening")

loop do
  line = getline(ev)
  break if line.nil?
  f = line.split(" ")
  break if f[0] == "gone"
  next if f[0] != "click"
  key = f[2]
  next if key.nil?
  say("key " + key)

  # any key after an error starts over
  if err
    acc = 0.0
    cur = "0"
    op = nil
    fresh = true
    err = false
  end

  case key
  when "c"
    acc = 0.0
    cur = "0"
    op = nil
    fresh = true
  when "neg"
    if cur[0, 1] == "-"
      cur = cur[1, cur.length - 1]
    else
      cur = "-" + cur
    end
    fresh = false
  when "dot"
    if fresh
      cur = "0"
      fresh = false
    end
    cur += "." if !cur.include?(".")
  when "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9"
    d = key[1, 1]
    if fresh
      cur = d
      fresh = false
    elsif cur == "0"
      cur = d
    elsif cur == "-0"
      cur = "-" + d
    else
      cur += d
    end
  when "add", "sub", "mul", "div"
    o = OPS[key]
    if !fresh || op.nil?
      r = op.nil? ? cur.to_f : apply(acc, cur.to_f, op)
      if r.nil?
        err = true
        cur = "Error"
      else
        acc = r
        cur = fmt(r)
      end
    end
    op = o
    fresh = true
  when "eq"
    if !op.nil?
      r = apply(acc, cur.to_f, op)
      if r.nil?
        err = true
        cur = "Error"
      else
        acc = r
        cur = fmt(r)
      end
      op = nil
      fresh = true
    end
  end

  put(win + "/display/value", cur)
end
