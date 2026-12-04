# weather.rb -- the Weather app's interface, written as files.
#
#	./weather		live: Refresh prints the trace, Quit stops the app
#
# Refresh asks the host's https service (mounted at $https) for
# https://1.1.1.1/cdn-cgi/trace and prints the body.  The service is
# netfs.c in the host: ctl takes "get URL", body holds the response body,
# status says "http CODE BYTES" or "error: ...".
#
# ARGV[0] is the mount point of the app's uitree. Nothing here is a
# binding: a control is a directory under win/main, a property is a file
# in it, a command is a line written to its ctl file, and a click is a
# line read from its events file. libux serves that tree and draws it;
# this builds the buttons and waits for their events.
#
# The layout goes to the app's ctl (the root), where paths are
# win/NAME/...; a node's own ctl resolves paths against that node.

app = ARGV[0]
# the host may pass the mount point, or only set $ui (uxkit does the latter)
app = File.read("/env/ui").chomp if app.nil?
if app.nil? || app.empty?
  $stderr.puts("usage: mruby9 weather.rb MOUNTPOINT")
  exit(1)
end
win = app + "/win/main"

# the host mounts its https service before it forks us; $https is the path
https = nil
begin
  https = File.read("/env/https").chomp
rescue
  https = nil
end

def get(path)
  File.read(path).chomp
end

def put(path, text)
  File.write(path, text)
end

def say(s)
  $stderr.puts("weather: " + s)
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
# children, the buttons.
layout = "tree win/main <<END\n"
layout += "div main : h-flex items-center justify-center size-full gap=8\n"
layout += "  button refresh tag=refresh label=Refresh\n"
layout += "  button quit tag=quit label=Quit\n"
layout += "END\n"

say("version " + get(app + "/version"))
begin
  put(app + "/ctl", "window main title=Weather\n")
  put(app + "/ctl", layout)
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

say("click Refresh to refresh, Quit to stop")
# the window's stream: the button's click, and "gone" when the window
# is closed (the close box), which ends the app the same way
ev = IO.open(win + "/events")
say("listening")

loop do
  line = getline(ev)
  break if line.nil?
  say("event: " + line.chomp)
  f = line.split(" ")
  break if f[0] == "gone"
  if f[0] == "click" && f[1] == "refresh"
    if https.nil? || https.empty?
      $stderr.puts("weather: no https service (run ./weather)")
    else
      begin
        File.write(https + "/ctl", "get https://1.1.1.1/cdn-cgi/trace\n")
        status = File.read(https + "/status").chomp
        if status.split(" ")[0] == "http"
          puts File.read(https + "/body")
        else
          $stderr.puts("weather: " + status)
        end
      rescue => e
        $stderr.puts("weather: refresh failed: " + e.message)
      end
    end
    next
  end
  if f[0] == "click" && f[1] == "quit"
    put(app + "/ctl", "quit\n")
    break
  end
end
