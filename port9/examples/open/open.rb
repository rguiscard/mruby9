# open.rb -- the Open app's interface, written as files.
#
#	./open			live: click the button, the app quits
#
# The window's menus are made in C, by the host: File > Quit ends the app
# there; File > Input… opens the host's own Input window, whose OK sends
# the typed text back as an "input ok text='…'" app event; Help > Help and
# Help > About also reach this script as app events. About builds an
# overlay (no title bar); Help builds a plain window that rio titles.
#
# ARGV[0] is the mount point of the app's uitree. Nothing here is a
# binding: a control is a directory under win/main, a property is a file
# in it, a command is a line written to its ctl file, and a click is a
# line read from its events file. libux serves that tree and draws it;
# this builds the one button and waits for it.
#
# The layout goes to the app's ctl (the root), where paths are
# win/NAME/...; a node's own ctl resolves paths against that node.

app = ARGV[0]
# the host may pass the mount point, or only set $ui (uxkit does the latter)
app = File.read("/env/ui").chomp if app.nil?
if app.nil? || app.empty?
  $stderr.puts("usage: mruby9 open.rb MOUNTPOINT")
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
  $stderr.puts("open: " + s)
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

# The whole window in one write. The first line is the window's root, the
# rest are its children, two spaces deeper. The root's style centres its
# one child, the button.
layout = "tree win/main <<END\n"
layout += "div main : h-flex items-center justify-center size-full\n"
layout += "  button quit tag=quit label=Quit\n"
layout += "END\n"

say("version " + get(app + "/version"))
begin
  put(app + "/ctl", "window main title=Open\n")
  put(app + "/ctl", layout)
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

# The About dialog (Help > About): the tree's alert-dialog in win/main/over.
# trender draws it as a dialog window with its title, description and one
# OK button; the node is closed (not deleted) to hide it, so a second
# About reuses it.
def about(win)
  path = win + "/over/about"
  say("about: path=" + path)
  begin
    put(win + "/ctl", "new alert-dialog over/about" \
        " title='About Open'" \
        " description='A 9front libux prototype.'" \
        " confirm=OK tag=about\n")
    say("about: created " + path)
  rescue => e
    # the node is there from a previous About: reuse it
    say("about: new refused (" + e.message + "), reusing " + path)
  end
  begin
    put(path + "/ctl", "open\n")
    say("about: opened " + path)
  rescue => e
    say("about: open failed: " + e.message)
  end
end

# The Help panel (Help > Help): a window of its own, not an overlay, so rio
# gives it a title bar. Same text and one OK button as About, built in the
# tree. The document is written once; after that Help only shows it again.
def help(app)
  w = app + "/win/help"
  begin
    unless File.exist?(w + "/state")
      doc = "tree win/help <<END\n"
      doc += "div main : v-flex size-full p=16 gap=10\n"
      doc += "  text title text='Open' : text-lg font-bold\n"
      doc += "  text text text='A 9front libux prototype.' : font-normal\n"
      doc += "  div row : h-flex justify-end\n"
      doc += "    button ok tag=help-ok label=OK\n"
      doc += "END\n"
      put(app + "/ctl", "window help title='Help Open' size=320,140\n")
      put(app + "/ctl", doc)
      say("help: built " + w)
    end
    put(w + "/state", "normal\n")
    say("help: shown")
  rescue => e
    say("help: failed: " + e.message)
  end
end

# The Input window (File > Input…): a tree window, so rio titles it and its
# controls are ordinary nodes the script can read and click. OK sends the
# field's text back to the loop below; Cancel and the close box just hide it.
def input(app)
  w = app + "/win/input"
  begin
    unless File.exist?(w + "/state")
      doc = "tree win/input <<END\n"
      doc += "div main : v-flex size-full p=12 gap=10\n"
      doc += "  input text tag=input-text : w-full\n"
      doc += "  text hint text='The text you enter is written to /tmp/9ux/open.err.' : text-sm font-normal\n"
      doc += "  div row : h-flex justify-end gap=8\n"
      doc += "    button cancel tag=input-cancel label=Cancel\n"
      doc += "    button ok tag=input-ok label=OK\n"
      doc += "END\n"
      put(app + "/ctl", "window input title='Input' size=360,160\n")
      put(app + "/ctl", doc)
      say("input: built " + w)
    end
    put(w + "/state", "normal\n")
    say("input: shown")
  rescue => e
    say("input: failed: " + e.message)
  end
end

# The Choose window (File > Choose…): a tree window with a table of the
# current directory. The table is a native list with columns, so it scrolls
# itself. Directories first, then files, each with its size. No action yet:
# Open and Cancel just hide the window.
def choose(app)
  w = app + "/win/choose"
  begin
    unless File.exist?(w + "/state")
      # columns go in the document as a here-value: writing the columns file
      # is buffered and applies at close, which left the table with one
      # column. rows change each open, so they are written to their file.
      doc = "tree win/choose <<END\n"
      doc += "div main : v-flex size-full p=12 gap=10\n"
      doc += "  table files tag=choose-files columns=<<COLS : flex-1 w-full\n"
      doc += "name\tName\t260\n"
      doc += "size\tSize\t90\n"
      doc += "COLS\n"
      doc += "  div row : h-flex justify-end gap=8\n"
      doc += "    button cancel tag=choose-cancel label=Cancel\n"
      doc += "    button ok tag=choose-ok label=Open\n"
      doc += "END\n"
      put(app + "/ctl", "window choose title='Choose' size=600,400\n")
      put(app + "/ctl", doc)
      say("choose: built " + w)
    end
    # the current directory, directories first, then by name.
    # Dir.entries has no "." or ".." here (see RUBY.md).
    dirs = []
    files = []
    Dir.entries(".").each do |name|
      if File.directory?(name)
        dirs << [name, "<dir>"]
      else
        files << [name, File.size(name).to_s + " B"]
      end
    end
    # a row is its id, then one field per column (settable takes f[0] as
    # the id and shows the rest), so the name appears twice: once as the
    # row's id, once as the Name column's text.
    rows = (dirs.sort + files.sort).map { |e| e[0] + "\t" + e[0] + "\t" + e[1] }.join("\n")
    put(w + "/files/rows", rows + "\n")
    put(w + "/state", "normal\n")
    say("choose: shown, " + (dirs.length + files.length).to_s + " entries")
  rescue => e
    say("choose: failed: " + e.message)
  end
end

say("click Quit to stop")
# The app's stream, not just the window's: menu actions arrive with no
# win=, and the About dialog's answer is emitted for its own dialog
# window. The app stream sees every event.
ev = IO.open(app + "/events")
say("listening")

loop do
  line = getline(ev)
  break if line.nil?
  say("event: " + line.chomp)
  f = line.split(" ")
  break if f[0] == "gone"
  if f[0] == "click" && f[1] == "quit"
    put(app + "/ctl", "quit\n")
    break
  end
  # File > Input…: the host forwards the menu action as an app event
  if f[0] == "input" && f[1] == "open"
    say("input event seen; opening the window")
    input(app)
  end
  # the Input window's OK: read the field and report it; Cancel just hides
  if f[0] == "click" && f[1] == "input-ok"
    begin
      say("input: " + get(app + "/win/input/text/value"))
      put(app + "/win/input/state", "hidden\n")
    rescue => e
      say("input: ok failed: " + e.message)
    end
  end
  if f[0] == "click" && f[1] == "input-cancel"
    begin
      put(app + "/win/input/state", "hidden\n")
    rescue => e
      say("input: cancel failed: " + e.message)
    end
  end
  # File > Choose…: the host forwards the menu action as an app event
  if f[0] == "choose" && f[1] == "open"
    say("choose event seen; opening the window")
    choose(app)
  end
  # the table's selection, as the row ids chosen (the file names)
  if f[0] == "select"
    begin
      say("choose: selected " + get(app + "/win/choose/files/value"))
    rescue => e
      say("choose: select failed: " + e.message)
    end
  end
  # Open reports the chosen name; Cancel just hides the window
  if f[0] == "click" && f[1] == "choose-ok"
    begin
      sel = get(app + "/win/choose/files/value")
      say("choose: open " + (sel == "" ? "(nothing selected)" : sel))
      put(app + "/win/choose/state", "hidden\n")
    rescue => e
      say("choose: open failed: " + e.message)
    end
  end
  if f[0] == "click" && f[1] == "choose-cancel"
    begin
      put(app + "/win/choose/state", "hidden\n")
    rescue => e
      say("choose: cancel failed: " + e.message)
    end
  end
  # the host turns the About menu's action into an app event (about open)
  if f[0] == "about"
    say("about event seen; opening the dialog")
    about(win)
  end
  # Help: a titled window, made once, shown again on later requests
  if f[0] == "help"
    say("help event seen; opening the window")
    help(app)
  end
  # the Help window's OK: hide it again (the close box asks; we keep it)
  if f[0] == "click" && f[1] == "help-ok"
    begin
      put(app + "/win/help/state", "hidden\n")
    rescue => e
      say("closing Help: " + e.message)
    end
  end
  # the About dialog was answered (OK, or its close box): hide it again
  if f[0] == "confirm" || f[0] == "cancel"
    begin
      put(win + "/over/about/ctl", "close\n")
    rescue => e
      say("closing About: " + e.message)
    end
  end
end
