MRuby::CrossBuild.new('minimal9') do |conf|
  conf.toolchain :gcc

  conf.gem core: 'mruby-compiler'
  conf.gembox 'stdlib'
  conf.gembox 'math'

  conf.gem core: 'mruby-sprintf'
  conf.gem core: 'mruby-struct'
  conf.gem core: 'mruby-pack'
  conf.gem core: 'mruby-metaprog'

  conf.gem core: 'mruby-errno'

  conf.gem core: 'mruby-time'
  conf.gem core: 'mruby-strftime'
  conf.gem core: 'mruby-random'
  conf.gem core: 'mruby-exit'

  conf.gem core: 'mruby-eval'
  conf.gem core: 'mruby-binding'
  conf.gem core: 'mruby-method'

#  conf.gem core: 'mruby-dir'
end
