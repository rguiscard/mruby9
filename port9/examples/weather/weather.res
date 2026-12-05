# Weather's resources: the File and Locations menus.
# mk compiles this to weather.rsrc next to weatherhost; uxres reads it.
# Item action IDs come from their titles: "Quit" is quit, "New York" is
# new-york.

resource MENU 128
menu id=128 title=File
item title=Quit key=Q
end

resource MENU 129
menu id=129 title=Locations
item title=Berlin
item 'title=New York'
item title=London
item title=Tokyo
end
