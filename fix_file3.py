# Python script to fix the PluginEditor.cpp file
with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'r', encoding='utf-8') as f:
    content = f.read()

# Positions we found:
# - NEW timerCallback diagnostic at: 51844
# - Real addBubble function at: 52054
# Need to find the closing brace of NEW timerCallback between these positions

search_start = 51844
close_brace = content.find('}\n\n', search_start)
if close_brace == -1:
    close_brace = content.find('}\n', search_start)

print(f"Close brace at: {close_brace}")
print(f"Real addBubble at: 52054")

if close_brace != -1 and close_brace < 52054:
    # Show what's around the close_brace
    print(f"Context around close_brace: ...{content[close_brace-50:close_brace+50]}...")
    
    # Remove everything between close_brace+1 and 52054
    new_content = content[:close_brace+1] + '\n' + content[52054:]
    with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'w', encoding='utf-8') as f:
        f.write(new_content)
    print("Fixed!")
else:
    print("Could not find proper boundaries")
    # Let's look for any } after search_start
    for i in range(search_start, min(search_start+500, len(content))):
        if content[i] == '}':
            print(f"Found }} at {i}: ...{content[i-20:i+30]}...")