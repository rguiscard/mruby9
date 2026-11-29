# mruby on 9front

This is porting mruby (currently 4.0.0) to 9front (hyper9), mostly by deepseek 4.1 as an experiment and prototype.

- [1] https://github.com/mruby/mruby
- [2] https://github.com/progrium/hyper9

## mruby variants

There are currently two variants, minimal-no-io and minimal-io. They are generated amalgam source code with corresponding build_option 'minimal.rb'. They include different mrbgems. For example, minimal-io has 'mruby-sprintf' while minimal-no-io doesn't. 

### minimal-no-io

This only includes mruby stdlib mrbgems and should be complied into a c program. An example hello.c and mkfile are provided.
In 'port9' directory, run `h9 --rc 'mk'` to compile and `h9 --rc 'hello'` to run.

### minimal-io

This includes many io fuctions, and an io extension for 9front. mruby-io is not included because it fits posix, not 9front.
Besides hello.c as an example, it also provide a mruby executable to run mruby script.
`h9 --rc 'mk mruby'` to compile mruby executable. `h9 --rc 'mruby examples/cal.rb'` to run examples cal.rb.

#### rbsh

An prototype shell-like mruby script with autocompletion and history support.
After compile mruby executable, run `h9 --rc 'examples/rbsh'`. Use up/down arrow key for history.
<TAB> for completion. Ctrl+D to quit. Ctrl+C to disrupt. 


