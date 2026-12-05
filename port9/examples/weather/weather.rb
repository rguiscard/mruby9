# weather.rb -- the Weather app's interface, written as files.
#
#	./weather		live: Locations selects a city, Quit stops the app
#
# Refresh asks the host's https service (mounted at $https) for Open-Meteo's
# current weather and 7-day daily forecast for the selected city, parses the
# JSON with JSON.parse (port9/json9.c), and shows a short summary in the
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

# Open-Meteo locations and unit.  Add or change cities here.  host.c forwards
# each Locations action as loc-NAME ("New York" -> loc-new-york) so the menu
# works whether the choice comes from the bar or from a tree invoke.
UNIT = "celsius"          # or "fahrenheit"

CITIES = {
  "Berlin"   => [52.52, 13.405],
  "New York" => [40.7128, -74.0060],
  "London"   => [51.5074, -0.1278],
  "Tokyo"    => [35.6762, 139.6503]
}

CITY_ACTIONS = {
  "loc-berlin"   => "Berlin",
  "loc-new-york" => "New York",
  "loc-london"   => "London",
  "loc-tokyo"    => "Tokyo"
}

selected = "Berlin"

# WMO weather interpretation codes, as used by Open-Meteo.
WMO = {
  0 => "clear", 1 => "mainly clear", 2 => "partly cloudy", 3 => "overcast",
  45 => "fog", 48 => "riming fog",
  51 => "light drizzle", 53 => "drizzle", 55 => "heavy drizzle",
  56 => "freezing drizzle", 57 => "heavy freezing drizzle",
  61 => "light rain", 63 => "rain", 65 => "heavy rain",
  66 => "freezing rain", 67 => "heavy freezing rain",
  71 => "light snow", 73 => "snow", 75 => "heavy snow", 77 => "snow grains",
  80 => "light showers", 81 => "showers", 82 => "violent showers",
  85 => "snow showers", 86 => "heavy snow showers",
  95 => "thunderstorm", 96 => "thunderstorm with hail",
  99 => "heavy thunderstorm with hail"
}

def forecast_url(lat, lon, unit)
  url = "https://api.open-meteo.com/v1/forecast?latitude=" + lat.to_s
  url += "&longitude=" + lon.to_s
  url += "&daily=weathercode,temperature_2m_max,temperature_2m_min"
  url += "&current_weather=true&timeformat=iso8601&timezone=auto"
  url += "&forecast_days=7"
  url += "&temperature_unit=" + unit
  url
end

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

def weather_name(code)
  WMO[code] || ("code " + code.to_s)
end

# Turn Open-Meteo's current_weather + daily objects into the text the result
# area shows.  Missing fields are left empty rather than raising; a malformed
# response is caught by the caller's rescue.
def forecast_text(city, data)
  cur = data["current_weather"] || {}
  daily = data["daily"] || {}
  cu = data["current_weather_units"] || {}
  du = data["daily_units"] || {}
  tempunit = cu["temperature"] || du["temperature_2m_max"] || "C"
  windunit = cu["windspeed"] || "km/h"
  coords = CITIES[city] || CITIES["Berlin"]
  times = daily["time"] || []
  codes = daily["weathercode"] || []
  mins = daily["temperature_2m_min"] || []
  maxs = daily["temperature_2m_max"] || []
  lines = []

  lines << city + "  " + (data["timezone"] || "Open-Meteo") + "  " +
           coords[0].to_s + ", " + coords[1].to_s
  lines << "Now " + cur["time"].to_s + ": " + cur["temperature"].to_s +
           tempunit + "  " + weather_name(cur["weathercode"]) +
           "  wind " + cur["windspeed"].to_s + " " + windunit
  lines << ""
  lines << "Daily forecast (" + times.length.to_s + " days):"
  i = 0
  while i < times.length
    lines << times[i].to_s + "  " + mins[i].to_s + ".." + maxs[i].to_s +
             tempunit + "  " + weather_name(codes[i])
    i += 1
  end
  lines.join("\n") + "\n"
end

def fetch_and_show(https, result, city)
  if https.nil? || https.empty?
    msg = "weather: no https service (run ./weather)"
    $stderr.puts(msg)
    put(result + "/value", msg + "\n")
    return
  end

  coords = CITIES[city] || CITIES["Berlin"]
  url = forecast_url(coords[0], coords[1], UNIT)
  begin
    File.write(https + "/ctl", "get " + url + "\n")
    status = File.read(https + "/status").chomp
    if status.split(" ")[0] == "http"
      body = File.read(https + "/body")
      text = forecast_text(city, JSON.parse(body))
      put(result + "/value", text)
      say("forecast updated for " + city)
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
  put(app + "/ctl", "window main 'title=Weather - " + selected + "'\n")
  put(app + "/ctl", layout)
  put(result + "/value", "Select a location or press Refresh.\n")
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

say("Select a location or press Refresh; File > Quit stops")
# The app's stream, not just the window's: menu actions are app events, and
# some of them carry no win=.  Sapp subscriptions see every event.
ev = IO.open(app + "/events")
say("listening")

loop do
  line = getline(ev)
  break if line.nil?
  say("event: " + line.chomp)
  f = line.split(" ")
  break if f[0] == "gone"
  if f[0] == "action" || f[0] == "loc"
    city = CITY_ACTIONS[f[1]]
    if city
      selected = city
      begin
        put(win + "/title", "Weather - " + city + "\n")
        fetch_and_show(https, result, selected)
      rescue => e
        say("location failed: " + e.message)
      end
      next
    end
  end
  if f[0] == "click" && f[1] == "refresh"
    fetch_and_show(https, result, selected)
    next
  end
end
