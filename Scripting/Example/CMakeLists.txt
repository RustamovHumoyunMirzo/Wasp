# Reference scripting-language plugin. It has no real VM: it exists to show and
# test the plugin contract end to end (copy it to start a real language).
wasp_add_script_plugin(Example SOURCES ExampleLanguage.c)
