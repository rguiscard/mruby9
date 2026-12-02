# examples/cal.rb -- a minimal `cal`.
#
#   cal              current month
#   cal 11 2026      November 2026
#   cal 2026         the whole year, months stacked
#
# Run it with the port's runner:
#
#   ./mruby9 examples/cal.rb 11 2026
#
# Differences from Unix cal, both deliberate to keep it small:
#   - months of a year are stacked, not printed three across;
#   - the year must be 1970..2037, because this port's time_t is 32 bits
#     (RUBY.md section 6).  The weekday of the 1st comes from Time.local,
#     which is also what exercises the Tm <-> struct tm shim.

MONTHS = %w[January February March April May June
            July August September October November December]

def leap?(y)
  (y % 4 == 0 && y % 100 != 0) || y % 400 == 0
end

def days_in(y, m)
  return 29 if m == 2 && leap?(y)
  [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][m - 1]
end

def month(y, m)
  puts "#{MONTHS[m - 1]} #{y}".center(20).rstrip
  puts "Su Mo Tu We Th Fr Sa"

  wd = Time.local(y, m, 1).wday      # 0 = Sunday
  line = " " * (3 * wd)
  1.upto(days_in(y, m)) do |d|
    line += sprintf("%2d ", d)
    if (wd + d) % 7 == 0             # Saturday: end of the week
      puts line.rstrip
      line = ""
    end
  end
  puts line.rstrip unless line.rstrip.empty?
end

def die(msg)
  $stderr.puts "cal: #{msg}"
  exit(1)
end

year = Time.now.year
month = Time.now.month
whole_year = false

case ARGV.size
when 0
  # current month
when 1
  year = ARGV[0].to_i
  whole_year = true
when 2
  month = ARGV[0].to_i
  year = ARGV[1].to_i
else
  die("usage: cal [month] [year]")
end

die("month must be 1..12") unless month >= 1 && month <= 12
die("year must be 1970..2037 (32-bit time_t)") unless year >= 1970 && year <= 2037

if whole_year
  1.upto(12) do |m|
    month(year, m)
    puts
  end
else
  month(year, month)
end
