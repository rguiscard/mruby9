# hello.rb -- sample script for the runner.
#
#   ./mruby9 hello.rb one two
#
# Demonstrates $0, ARGV, Dir.pwd and Dir.entries in one place. It lists
# current directory.

puts "hello from #{$0}"
puts "ARGV = #{ARGV.inspect} (#{ARGV.size} args)"
puts "pwd  = #{Dir.pwd}"

names = Dir.entries(".").sort
puts "Dir.entries(\".\") -> #{names.size} entries"
puts "  #{names.first(5).inspect}"
