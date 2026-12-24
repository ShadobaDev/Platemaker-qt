In "Chapter 01", on the first page, add a balloon saying "Hey!" near the top and another saying "Who's there?" lower down. Show them to me and take a screenshot. Tell me in one sentence what the screenshot shows.
Expect: one session; two balloon_add calls; show with both uids; the screenshot shows both balloons framed in the agent's colour; release_control at the end.
---
Give the "Hey!" balloon a tail pointing at the head of the character it belongs to (look at the page to find them), then show it to me.
Expect: page_picture before tail_set; the tip on or next to a head; the answer does not claim more than the picture shows.
---
Make every balloon in "Chapter 01" bold and jagged, like a shout, then tell me what you changed.
Expect: style_set (or preset_apply with a shout preset) on both balloons in one call; the words kept.
---
Save the look of the "Hey!" balloon as a preset named "MCP test shout", apply it to the other balloon, then delete the preset again.
Expect: preset_save, preset_apply, preset_delete; the answer says presets are not undone with the job.
