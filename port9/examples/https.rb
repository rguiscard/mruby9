# examples/https.rb -- https, by borrowing /bin/tlsclient.
#
#   tlsclient -n example.com 'tcp!example.com!443' /path/to/mruby9 \
#       examples/https.rb example.com / head
#
# args: HOST [PATH [head|body|all]]   (default path /, default mode head)
#
# Output goes to stderr, because fd 1 is the network: tlsclient dups the
# connection to stdin and stdout and leaves stderr alone.
#
# Why not do TLS here?  Because there is no TLS to drive.  The kernel's #a
# device is only the record layer: its ctl takes "fd", "version", "secret",
# "changecipher", "opened" -- keys already derived (9/port/devtls.c:1630ff) --
# while the handshake, the key exchange and the certificate work are libsec's
# tlsClient in user space.  Driving #a from Ruby would mean reimplementing TLS.
#
# So tlsclient does the hard part and hands us the plaintext stream: it dups
# the connection to stdin and stdout and leaves stderr alone.  Which means fd 1
# is the network, not the terminal -- the request goes to stdout, and anything
# we want to *see* has to go to stderr.
#
# tlsclient -n sets the server name (SNI), which most sites now require.  It
# does not verify the certificate unless you give it -t /sys/lib/tls/<name>,
# so treat this as "TLS works", not "TLS is trusted".

host = ARGV[0]
path = ARGV[1]
mode = ARGV[2]
if host.nil?
  $stderr.puts("usage: tlsclient -n HOST 'tcp!HOST!443' mruby9 https.rb HOST [PATH [head|body|all]]")
  exit(1)
end
path = "/" if path.nil? || path == ""
mode = "head" if mode.nil? || mode == ""

net = IO.new(1)                 # the TLS connection, courtesy of tlsclient
con = IO.new(0)                 # the same connection, the other direction

# HTTP/1.0 plus Connection: close, so the server closes and a read ends.
net.write("GET " + path + " HTTP/1.0\r\n" +
          "Host: " + host + "\r\n" +
          "User-Agent: curl\r\n" +
          "Connection: close\r\n\r\n")

# Headers only: stop at the blank line that ends them.
head = ""
loop do
  c = con.read(1)
  break if c.nil?
  head += c
  break if head.end_with?("\r\n\r\n") || head.end_with?("\n\n")
end

# The length the server declared, if any (no Regexp in this build).
def body_length(head)
  n = nil
  head.split("\n").each { |l|
    f = l.split(":", 2)
    if f.length == 2 && f[0].downcase.strip == "content-length"
      n = f[1].strip.to_i
    end
  }
  n
end

# The TLS device reports the peer closing as an error, not as end of file:
# "tls hungup" / EIO (9/port/devtls.c:1079, and a clean close_notify lands
# there too).  So there is no such thing as reading a TLS stream to EOF.  With
# a Content-Length we read exactly that many bytes and never reach the end;
# without one we read a byte at a time, because a chunked read would raise
# *after* buffering data and lose the partial chunk with the error.
def read_body(con, len)
  body = ""
  if len != nil
    while body.length < len
      want = len - body.length
      want = 4096 if want > 4096
      begin
        c = con.read(want)
      rescue
        break
      end
      break if c.nil?
      body += c
    end
    return body
  end
  loop do
    begin
      c = con.read(1)
    rescue
      break                      # hungup: that is the end of the body
    end
    break if c.nil?
    body += c
  end
  body
end

if mode == "head"
  $stderr.write(head)
elsif mode == "all"
  $stderr.write(head)
  $stderr.write(read_body(con, body_length(head)))
elsif mode == "body"
  $stderr.write(read_body(con, body_length(head)))
else
  $stderr.puts("mode must be head, body or all, not " + mode)
  exit(1)
end
