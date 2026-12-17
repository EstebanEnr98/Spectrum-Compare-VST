# Python script to fix the PluginEditor.cpp file
with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'r', encoding='utf-8') as f:
    content = f.read()

# The file has the NEW timerCallback, then orphaned code, then addBubble
# Let's find the addBubble that comes AFTER the new timerCallback

# First, find all "addBubble" occurrences
import re
matches = list(re.finditer(r'addBubble', content))
print(f"Found {len(matches)} 'addBubble' occurrences")
for i, m in enumerate(matches):
    # Show context
    start = max(0, m.start()-20)
    end = min(len(content), m.end()+50)
    print(f"  {i}: pos {m.start()}: ...{content[start:end]}...")

# Find the diagnostic lines
diag_matches = list(re.finditer(r'diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes\(\)-diagnosticStartMs;', content))
print(f"\nFound {len(diag_matches)} diagnostic lines")
for i, m in enumerate(diag_matches):
    start = max(0, m.start()-20)
    end = min(len(content), m.end()+50)
    print(f"  {i}: pos {m.start()}: ...{content[start:end]}...")