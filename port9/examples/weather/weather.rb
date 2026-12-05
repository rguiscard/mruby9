# weather.rb -- the Weather app's interface, written as files.
#
#	./weather		live: Locations selects a city, Quit stops the app
#
# The host's https service (mounted at $https) supplies Open-Meteo's current
# weather and 7-day daily forecast for the selected city.  The script parses
# the JSON with JSON.parse (port9/json9.c), shows the current conditions in a
# 60x60 icon slot plus labels, and the daily rows in a read-only textarea.
# The service is netfs.c in the host: ctl takes "get URL", body
# holds the response body, status says "http CODE BYTES" or "error: ...".
#
# ARGV[0] is the mount point of the app's uitree. Nothing here is a
# binding: a control is a directory under win/main, a property is a file
# in it, a command is a line written to its ctl file, and a click is a
# line read from its events file. libux serves that tree and draws it;
# this builds the current block and daily textarea and waits for events.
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

# SVG icons converted from assets/*.svg.  A code with no file leaves the
# icon slot empty.  The icon set names moderate rain 62, while WMO uses 63.
ICON_CODES = [0, 1, 2, 3, 45, 48, 51, 53, 55, 61, 62, 65, 66, 67,
              71, 73, 75, 77, 80, 81, 82, 85, 86, 95, 96, 99]
ICONS = {}
ICON_CODES.each do |code|
  ICONS[code] = "assets/" + code.to_s + "-libux.svg"
end
ICONS[63] = ICONS[62]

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

# Split Open-Meteo's current_weather and daily objects into the values the
# current block shows and the rows the daily textarea shows.
def forecast_parts(city, data)
  cur = data["current_weather"] || {}
  daily = data["daily"] || {}
  cu = data["current_weather_units"] || {}
  du = data["daily_units"] || {}
  tempunit = cu["temperature"] || du["temperature_2m_max"] || "C"
  windunit = cu["windspeed"] || "km/h"
  times = daily["time"] || []
  codes = daily["weathercode"] || []
  mins = daily["temperature_2m_min"] || []
  maxs = daily["temperature_2m_max"] || []
  current = {
    "place" => city + "  " + (data["timezone"] || "Open-Meteo"),
    "temp" => cur["temperature"].to_s + tempunit,
    "condition" => weather_name(cur["weathercode"]),
    "wind" => "wind " + cur["windspeed"].to_s + " " + windunit,
    "code" => cur["weathercode"]
  }
  days = []
  i = 0
  while i < times.length
    days << {
      "date" => times[i].to_s,
      "min" => mins[i].to_s,
      "max" => maxs[i].to_s,
      "condition" => weather_name(codes[i])
    }
    i += 1
  end
  [current, days, tempunit]
end

def daily_text(days, tempunit)
  lines = []
  days.each do |d|
    lines << d["date"] + "  " + d["min"] + ".." + d["max"] +
             tempunit + "  " + d["condition"]
  end
  lines.join("\n") + "\n"
end

def set_label(path, text)
  put(path + "/ctl", "set . 'text=" + text.gsub("'", "''") + "'\n")
end

def set_icon(path, code)
  src = code.nil? ? nil : ICONS[code.to_i]
  if src.nil?
    put(path + "/ctl", "set . src=''\n")
  else
    put(path + "/ctl", "set . src=" + src + "\n")
  end
end

def show_loading(ui, city)
  set_label(ui["place"], city)
  set_label(ui["temp"], "Loading...")
  set_label(ui["condition"], "")
  set_label(ui["wind"], "")
  set_icon(ui["icon"], nil)
  put(ui["daily"] + "/value", "\n")
end

def show_error(ui, msg)
  set_label(ui["condition"], msg)
  set_label(ui["temp"], "")
  set_label(ui["wind"], "")
  set_icon(ui["icon"], nil)
  put(ui["daily"] + "/value", "\n")
end

def show_forecast(ui, current, days, tempunit)
  set_label(ui["place"], current["place"])
  set_label(ui["temp"], current["temp"])
  set_label(ui["condition"], current["condition"])
  set_label(ui["wind"], current["wind"])
  set_icon(ui["icon"], current["code"])
  put(ui["daily"] + "/value", daily_text(days, tempunit))
end

def fetch_and_show(https, ui, city)
  if https.nil? || https.empty?
    msg = "weather: no https service (run ./weather)"
    $stderr.puts(msg)
    show_error(ui, msg)
    return
  end

  coords = CITIES[city] || CITIES["Berlin"]
  url = forecast_url(coords[0], coords[1], UNIT)
  begin
    File.write(https + "/ctl", "get " + url + "\n")
    status = File.read(https + "/status").chomp
    if status.split(" ")[0] == "http"
      body = File.read(https + "/body")
      current, days, tempunit = forecast_parts(city, JSON.parse(body))
      show_forecast(ui, current, days, tempunit)
      say("forecast updated for " + city)
    else
      msg = "weather: " + status
      $stderr.puts(msg)
      show_error(ui, msg)
    end
  rescue => e
    msg = "weather: fetch failed: " + e.message
    $stderr.puts(msg)
    show_error(ui, msg)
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
# rest are its children, two spaces deeper. The current conditions sit in a
# 60x60 icon slot plus labels; the daily forecast fills the rest.
ui = {
  "place" => win + "/current/current-text/current-place",
  "temp" => win + "/current/current-text/current-temp",
  "condition" => win + "/current/current-text/current-condition",
  "wind" => win + "/current/current-text/current-wind",
  "icon" => win + "/current/icon-slot/current-icon",
  "daily" => win + "/daily"
}
layout = "tree win/main <<END\n"
layout += "div main : v-flex size-full p=8 gap=8\n"
layout += "  div current : h-flex items-start gap=10\n"
layout += "    div icon-slot : w=60 h=60 bg=muted\n"
layout += "      svg current-icon src=assets/0-libux.svg : w=60 h=60\n"
layout += "    div current-text : v-flex flex-1 gap=2\n"
layout += "      text current-place : font-bold\n"
layout += "      text current-temp : text-lg font-bold\n"
layout += "      text current-condition : text-sm\n"
layout += "      text current-wind : text-sm\n"
layout += "  div divider : w-full h=1 bg=border\n"
layout += "  textarea daily readonly : w-full flex-1 text-sm\n"
layout += "END\n"

say("version " + get(app + "/version"))
begin
  put(app + "/ctl", "window main 'title=Weather - " + selected + "'\n")
  put(app + "/ctl", layout)
  show_loading(ui, selected)
rescue => e
  say("the layout was refused: " + e.message)
  exit(1)
end

say("Select a location; File > Quit stops")
# The app's stream, not just the window's: menu actions are app events, and
# some of them carry no win=.  Sapp subscriptions see every event.
ev = IO.open(app + "/events")
say("listening")

# No Refresh button: fetch the default city once, then follow Locations.
fetch_and_show(https, ui, selected)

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
        show_loading(ui, selected)
        fetch_and_show(https, ui, selected)
      rescue => e
        say("location failed: " + e.message)
      end
      next
    end
  end
end
