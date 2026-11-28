MRuby::CrossBuild.new('minimal') do |conf|
  conf.toolchain :gcc
  conf.cc.defines << 'MRB_NO_STDIO'

  conf.gem core: 'mruby-compiler'
  conf.gembox 'stdlib'
  conf.gembox 'math'
end
