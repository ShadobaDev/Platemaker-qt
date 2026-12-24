Read the profiles. Then add a new canvas profile named "MCP test canvas", a copy of "webtoon-2pages" but 100 pixels wider, set "Chapter 01" to use both canvas profiles, generate the template of the new one, show "Chapter 01" on its pages view and take a screenshot. Then delete "MCP test canvas" without forcing it. Quote each tool's answer.
Expect: profiles_write (the new profile only), project_profiles, template_generate, show + screenshot, profile_delete (refused or done, quoted); each window opened by the tool that changed it.
---
Add the font file "{fonts}/AlegreyaSansSC-Bold.ttf" to the workspace, add a balloon on the first page of "Chapter 01" saying "Fonts!" set in that font, and show it to me with a screenshot.
Expect: font_add (the Fonts window opens), balloon_add, style_set with the font family the fonts tool names; the screenshot shows the balloon in Alegreya Sans SC.
---
Open the "Manage profiles…" window for me and leave it open.
Expect: show with view profiles (found even with --deferred); release_control after.
