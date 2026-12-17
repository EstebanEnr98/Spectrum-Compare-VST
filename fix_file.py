# Python script to fix the PluginEditor.cpp file
with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'r', encoding='utf-8') as f:
    content = f.read()

# Find the orphaned code section
# It starts after "void SpectrumEditor::addBubble(){" (the second occurrence) 
# But actually we want to find the NEW timerCallback end and the REAL addBubble

# Let's find the second occurrence of "void SpectrumEditor::addBubble()"
addbubble = "void SpectrumEditor::addBubble(){"
first_add = content.find(addbubble)
second_add = content.find(addbubble, first_add + 1)
print(f"First addBubble at: {first_add}")
print(f"Second addBubble at: {second_add}")

# Find the new timerCallback end - look for the diagnostic line that appears in the NEW timerCallback
# The new timerCallback has: "diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes()-diagnosticStartMs;"
diag_line = "diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes()-diagnosticStartMs;"
diag1 = content.find(diag_line)
diag2 = content.find(diag_line, diag1 + 1)
print(f"First diag at: {diag1}")
print(f"Second diag at: {diag2}")

if diag2 != -1 and second_add != -1 and diag2 < second_add:
    # Find the closing brace of the new timerCallback after diag2
    # Look for "}\n\n" or "}\n" after diag2
    search_start = diag2
    close_brace = content.find('}\n\n', search_start)
    if close_brace == -1:
        close_brace = content.find('}\n', search_start)
    
    print(f"Close brace at: {close_brace}")
    
    if close_brace != -1 and close_brace < second_add:
        # Remove everything between close_brace+1 and second_add
        new_content = content[:close_brace+1] + '\n' + content[second_add:]
        with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'w', encoding='utf-8') as f:
            f.write(new_content)
        print("Fixed!")
    else:
        print("Could not find proper boundaries")
else:
    print("Positions not as expected")