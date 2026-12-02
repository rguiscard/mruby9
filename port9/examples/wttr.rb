# examples/wttr.rb -- fetch a plain-HTTP URL through the /net file tree.
#
#   ./mruby9 examples/wttr.rb                      wttr.in, current conditions
#   ./mruby9 examples/wttr.rb wttr.in /?T          same, spelled out
#   ./mruby9 examples/wttr.rb example.com /        any plain-HTTP host
#
# The network must be allowed for that name:
#
#   h9 --net-allow 'tcp!wttr.in!80' --rc 'mruby9 examples/wttr.rb'
#
# Plain HTTP only.  This talks TCP through /net/tcp; TLS lives in libsec, not
# in the file tree, so https:// needs webfs (see RUBY.md).
#
# Two Plan 9 details that are not obvious:
#   - the ip device accepts a *numeric* address, so the name is resolved first
#     by asking /net/cs -- exactly what dial(2) does before writing "connect";
#   - a connection stays up while any of its files is open, so ctl is held
#     open until the body has been read.

host = ARGV[0] || "wttr.in"
path = ARGV[1] || "/?T"

def die(msg)
  $stderr.puts "wttr: #{msg}"
  exit(1)
end

# 1. resolve: /net/cs answers with the clone path and the numeric address.
# No trailing newline: cs treats the entire write as the dial string, so
# "tcp!host!http\n" would look for a service named "http\n" and fail with
# "no translation for port found".  (The same trap bites rc's echo.)
# The service is a *name* ("http"): hyper9's cs has a service table but no
# numeric one, while 9front's cs accepts either form.
cs = IO.open("/net/cs", "r+")
cs.write("tcp!#{host}!http")      # no trailing newline: cs takes the whole write
cs.seek(0)
reply = cs.gets
cs.close
die("cannot resolve #{host}") if reply.nil?
addr = reply.chomp.split(" ").last
die("cannot resolve #{host}: #{reply.chomp}") unless addr.include?("!")

# 2. open a connection and point it at the address
ctl = IO.open("/net/tcp/clone", "r+")
n = ctl.gets.chomp
ctl.write("connect #{addr}")

# 3. HTTP/1.0: the server closes after the body, so read to EOF
data = IO.open("/net/tcp/#{n}/data", "r+")
data.write "GET #{path} HTTP/1.0\r\n"
data.write "Host: #{host}\r\n"
data.write "User-Agent: curl\r\n"     # wttr.in picks output format *and* scheme from this
data.write "Accept: */*\r\n\r\n"
resp = data.read
data.close
ctl.close

# 4. drop the response headers
head, body = resp.split("\r\n\r\n", 2)
die("no header terminator in response:\n#{resp}") if body.nil?

status = head.split("\r\n")[0]
$stderr.puts(status) unless status.include?(" 200")
puts body
