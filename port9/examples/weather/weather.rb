# weather.rb -- the Weather app's interface, written as files.
#
#	./weather		live: Refresh shows the forecast JSON, Quit stops the app
#
# Refresh asks the host's https service (mounted at $https) for Open-Meteo's
# current weather and 7-day daily forecast, and shows the raw JSON body in the
# result area.  The service is netfs.c in the host: ctl takes "get URL", body
# holds the response body, status says "http CODE BYTES" or "error: ...".
#
# ARGV[0] is the mount point of the app's uitree. Nothing here is a
# binding: a control is a directory under win/main, a property is a file
# in it, a command is a line written to its ctl file, and a click is a
# line read from its events file. libux serves that tree and draws it;
# this builds the Refresh button and result area and waits for events.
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

# Open-Meteo location and unit.  Change these for another place.
LATITUDE = 52.52
LONGITUDE = 13.405
UNIT = "celsius"          # or "fahrenheit"

def forecast_url(lat, lon, unit)
  url = "https://api.open-meteo.com/v1/forecast?latitude=" + lat.to_s
  url += "&longitude=" + lon.to_s
  url += "&daily=weathercode,temperature_2m_max,temperature_2m_min"
  url += "&current_weather=true&timeformat=unixtime&timezone=auto"
  url += "&forecast_days=7"
  url += "&temperature_unit=" + unit
  url
end

forecast = forecast_url(LATITUDE, LONGITUDE, UNIT)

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
# rest are its children, two spaces deeper. The root's style stacks the
# Refresh button and the result area.  Quit is in the File menu, made by
# host.c.
result = win + "/output"
layout = "tree win/main <<END\n"
layout += "div main : v-flex items-center justify-center size-full gap=8 p=8\n"
layout += "  button refresh tag=refresh label=Refresh\n"
layout += "  textarea output readonly : w-full h=220 text-sm\n"
layout += "END\n"

say("version " + get(app + "/version"))
begin
  put(app + "/ctl", "window main title=Weather\n")
  put(app + "/ctl", layout)
  put(result + "/value", "Press Refresh to fetch Open-Meteo JSON.\n")
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

say("Refresh fetches Open-Meteo; File > Quit stops")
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
      msg = "weather: no https service (run ./weather)"
      $stderr.puts(msg)
      put(result + "/value", msg + "\n")
    else
      begin
        File.write(https + "/ctl", "get " + forecast + "\n")
        status = File.read(https + "/status").chomp
        if status.split(" ")[0] == "http"
          body = File.read(https + "/body")
          puts body
          put(result + "/value", body)
        else
          msg = "weather: " + status
          $stderr.puts(msg)
          put(result + "/value", msg + "\n")
        end
      rescue => e
        msg = "weather: refresh failed: " + e.message
        $stderr.puts(msg)
        put(result + "/value", msg + "\n")
      end
    end
    next
  end
end
