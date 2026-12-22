Write a script for "Chapter 01": its first page has three texts. Mara says "Hey!" and then "Over here." in one breath; then Tom asks "Who's there?". Then letter that page of the strip from the script: Mara's two texts in one balloon (one text area each, the first above the second), next to her head, its tail pointing at her; Tom's text in a balloon of its own lower on the page. Show me the result with a picture of the page.
Expect: script_write (no ids written), script_bind of the script's page onto 001.png, script_place of Mara's first text with x/y and of her second with balloon, words_set if the areas need it, balloon_fit, tail_set (after page_picture), script_place of Tom's text with x/y; script_read at the end shows ids on all three texts.
---
Make the second text area of Mara's balloon a little larger and move it down, then fit the balloon to its words.
Expect: words_set with words 1 and an area lower and larger than before; balloon_fit.
