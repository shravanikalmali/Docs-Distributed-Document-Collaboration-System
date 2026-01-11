#!/bin/bash

echo "============================================================================"
echo "VIEW COMMAND COMPREHENSIVE TEST"
echo "============================================================================"
echo
echo "This test verifies all VIEW command variants:"
echo "  - VIEW (user's files only)"
echo "  - VIEW -a (all files)"
echo "  - VIEW -l (user's files with details)"
echo "  - VIEW -al (all files with details)"
echo
echo "============================================================================"
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

# Start with user1
echo "PHASE 1: User1 Operations"
echo "=========================================="
(
echo "user1"
sleep 1

echo "CREATE wowee.txt"
sleep 1

echo "WRITE wowee.txt 0"
sleep 1
echo "1 This is wowee dot txt. A file that contains lots of random text to make it longer than average. It has multiple words and characters."
sleep 1
echo "ETIRW"
sleep 2

echo "CREATE nuh_uh.txt"
sleep 1

echo "WRITE nuh_uh.txt 0"
sleep 1
echo "1 Nuh uh!"
sleep 1
echo "ETIRW"
sleep 2

echo "EXIT"
) | timeout 30 ./client 127.0.0.1 9999 2>&1 | grep -E "created|Write Successful" | head -10

echo
echo "PHASE 2: User2 Operations (for file access control testing)"
echo "=========================================="
(
echo "user2"
sleep 1

echo "CREATE grades.txt"
sleep 1

echo "WRITE grades.txt 0"
sleep 1
echo "1 Student performance data and grades stored here. Multiple grades recorded."
sleep 1
echo "ETIRW"
sleep 2

echo "EXIT"
) | timeout 30 ./client 127.0.0.1 9999 2>&1 | grep -E "created|Write Successful" | head -10

echo
echo "PHASE 3: VIEW Command Tests (User1)"
echo "=========================================="
echo

(
echo "user1"
sleep 1

echo "--- TEST 1: VIEW (user's files only) ---"
echo "VIEW"
sleep 2

echo "--- TEST 2: VIEW -a (all files) ---"
echo "VIEW -a"
sleep 2

echo "--- TEST 3: VIEW -l (user's files with details) ---"
echo "VIEW -l"
sleep 2

echo "--- TEST 4: VIEW -al (all files with details) ---"
echo "VIEW -al"
sleep 2

echo "EXIT"
) | timeout 60 ./client 127.0.0.1 9999 2>&1 | tee view_test_output.txt

echo
echo "============================================================================"
echo "TEST RESULTS ANALYSIS"
echo "============================================================================"
echo

# Parse the output
echo "📊 FILE COUNTS:"
echo

VIEW_COUNT=$(grep -A 50 "TEST 1: VIEW" view_test_output.txt | grep -v "^--" | grep "\.txt" | wc -l)
echo "  VIEW (user1 files): $VIEW_COUNT files"

VIEW_A_COUNT=$(grep -A 50 "TEST 2: VIEW -a" view_test_output.txt | grep -v "^--" | grep "\.txt" | wc -l)
echo "  VIEW -a (all files): $VIEW_A_COUNT files"

VIEW_L_COUNT=$(grep -A 100 "TEST 3: VIEW -l" view_test_output.txt | grep "\.txt" | wc -l)
echo "  VIEW -l (user1 details): $VIEW_L_COUNT files (should have table format)"

VIEW_AL_COUNT=$(grep -A 100 "TEST 4: VIEW -al" view_test_output.txt | grep "\.txt" | wc -l)
echo "  VIEW -al (all details): $VIEW_AL_COUNT files (should have table format)"

echo
echo "📋 FORMAT CHECKS:"
echo

if grep -A 100 "TEST 3: VIEW -l" view_test_output.txt | grep -q "FILENAME\|OWNER\|MODIFIED"; then
    echo "  ✅ VIEW -l: Has table header/columns"
else
    echo "  ⚠️  VIEW -l: May be missing table format"
fi

if grep -A 100 "TEST 4: VIEW -al" view_test_output.txt | grep -q "FILENAME\|OWNER\|MODIFIED"; then
    echo "  ✅ VIEW -al: Has table header/columns"
else
    echo "  ⚠️  VIEW -al: May be missing table format"
fi

echo
echo "✅ FILE CONTENT PREVIEW:"
echo

echo "  Files created by user1:"
grep -A 50 "TEST 1: VIEW" view_test_output.txt | grep "\.txt" | head -5

echo
echo "  All files visible with VIEW -a:"
grep -A 50 "TEST 2: VIEW -a" view_test_output.txt | grep "\.txt" | head -5

echo
echo "============================================================================"
echo "DETAILED OUTPUT (Last 100 lines)"
echo "============================================================================"
tail -100 view_test_output.txt

echo
echo "============================================================================"
echo "✅ TEST COMPLETE"
echo "============================================================================"
