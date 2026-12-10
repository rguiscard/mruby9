# open.rb -- the Open app's interface, written as files.
#
#	./open			live: click the button, the app quits
#
# The window's menus are made in C, by the host: File > Quit ends the app
# there; Help > Help and Help > About reach this script as app events.
# About builds an overlay (no title bar); Help builds a plain window,
# which rio gives a title bar.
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
