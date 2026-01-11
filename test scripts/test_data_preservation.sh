#!/bin/bash

echo "====================================="
echo "DATA PRESERVATION & INSERTION TEST"
echo "====================================="
echo "Testing that WRITE operations:"
echo "1. Don't destroy existing words"
echo "2. Properly insert at correct indices"
echo "3. Shift remaining words correctly"
echo "====================================="
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

(
echo "testuser"
sleep 1

echo "=== OPERATION 1: Create file with initial content ==="
echo "CREATE myfile.txt"
sleep 1

echo "WRITE myfile.txt 0"
sleep 1
echo "1 0 Im just a mouse."
sleep 1
echo "ETIRW"
sleep 2

echo "READ myfile.txt"
sleep 1

echo "=== OPERATION 2: Insert at word index 3 (should shift 'a mouse.') ==="
echo "WRITE myfile.txt 0"
sleep 1
echo "1 3 deeply mistaken hollow"
sleep 1
echo "ETIRW"
sleep 2

echo "READ myfile.txt"
sleep 1

echo "=== OPERATION 3: Complete sentence with period ==="
echo "WRITE myfile.txt 0"
sleep 1
echo "1 8 ."
sleep 1
echo "ETIRW"
sleep 2

echo "READ myfile.txt"
sleep 1

echo "=== OPERATION 4: Append sentence 1 ==="
echo "WRITE myfile.txt 1"
sleep 1
echo "1 0 I dont like PNS"
sleep 1
echo "ETIRW"
sleep 2

echo "READ myfile.txt"
sleep 1

echo "=== OPERATION 5: Insert at index 3 in sentence 1 (insert T-T, shift PNS) ==="
echo "WRITE myfile.txt 1"
sleep 1
echo "1 3 T-T"
sleep 1
echo "ETIRW"
sleep 2

echo "READ myfile.txt"
sleep 1

echo "EXIT"
) | timeout 60 ./client 127.0.0.1 9999 2>&1 | tee data_preservation_test.txt

echo
echo "====================================="
echo "ANALYSIS"
echo "====================================="

echo ""
echo "Checking Operation 2 (Insert at index 3)..."
if grep -A 5 "OPERATION 2" data_preservation_test.txt | grep -q "deeply mistaken hollow"; then
    echo "✅ Found 'deeply mistaken hollow' - words were inserted"
    if grep -A 5 "OPERATION 2" data_preservation_test.txt | grep -q "mouse"; then
        echo "✅ Found 'mouse' after insertion - data WAS preserved!"
    else
        echo "❌ 'mouse' missing - DATA WAS DESTROYED"
    fi
else
    echo "❌ 'deeply mistaken hollow' not found"
fi

echo ""
echo "Checking Operation 5 (Insert T-T at index 3)..."
if grep -A 5 "OPERATION 5" data_preservation_test.txt | grep -q "T-T"; then
    echo "✅ Found 'T-T' - word was inserted"
    if grep -A 5 "OPERATION 5" data_preservation_test.txt | grep -q "PNS"; then
        echo "✅ Found 'PNS' after T-T - data WAS preserved (shift worked)!"
    else
        echo "❌ 'PNS' missing - DATA WAS DESTROYED"
    fi
else
    echo "❌ 'T-T' not found"
fi

echo ""
echo "Full output saved to: data_preservation_test.txt"
echo "====================================="
