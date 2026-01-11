#!/bin/bash

echo "====================================="
echo "INFO COMMAND TEST"
echo "====================================="
echo "Testing INFO command returns proper"
echo "file metadata with formatted dates"
echo "====================================="
echo

cd /home/shravanikalmali/Desktop/18_nov_osn_course_project/course-project-blue-screen-of-death

(
echo "infouser"
sleep 1

echo "=== CREATE file ==="
echo "CREATE info_test.txt"
sleep 1

echo "=== WRITE some content ==="
echo "WRITE info_test.txt 0"
sleep 1
echo "0 This is test content for INFO"
sleep 0.5
echo "ETIRW"
sleep 2

echo "=== REQUEST FILE INFO ==="
echo "INFO info_test.txt"
sleep 2

echo "=== ADD ACCESS and TEST AGAIN ==="
echo "ADDACCESS info_test.txt otheruser R"
sleep 1

echo "INFO info_test.txt"
sleep 2

echo "EXIT"
) | timeout 60 ./client 127.0.0.1 9999 2>&1 | tee info_test_output.txt

echo
echo "====================================="
echo "INFO COMMAND TEST RESULTS"
echo "====================================="
echo

# Check for CREATE success
if grep -q "File 'info_test.txt' created successfully" info_test_output.txt; then
    echo "✅ CREATE: PASSED"
else
    echo "❌ CREATE: FAILED"
fi

# Check for WRITE success
if grep -q "Write Successful" info_test_output.txt; then
    echo "✅ WRITE: PASSED"
else
    echo "❌ WRITE: FAILED"
fi

echo ""
echo "INFO OUTPUT VERIFICATION:"
echo ""

# Check for required INFO fields
if grep -q "File: info_test.txt" info_test_output.txt; then
    echo "✅ File name included"
else
    echo "❌ File name missing"
fi

if grep -q "Owner: infouser" info_test_output.txt; then
    echo "✅ Owner included"
else
    echo "❌ Owner missing"
fi

if grep -q "Created:" info_test_output.txt; then
    echo "✅ Created timestamp included"
    # Check if it's formatted (not just unix time)
    if grep "Created: 202[0-9]-" info_test_output.txt > /dev/null; then
        echo "   ✅ Date is properly formatted (YYYY-MM-DD HH:MM)"
    else
        echo "   ⚠️  Date format might be Unix timestamp"
    fi
else
    echo "❌ Created timestamp missing"
fi

if grep -q "Last Modified:" info_test_output.txt; then
    echo "✅ Last Modified timestamp included"
else
    echo "❌ Last Modified missing"
fi

if grep -q "Size:" info_test_output.txt; then
    echo "✅ File size included"
else
    echo "❌ File size missing"
fi

if grep -q "Access:" info_test_output.txt; then
    echo "✅ Access control list included"
else
    echo "❌ Access control missing"
fi

if grep -q "Last Accessed:" info_test_output.txt; then
    echo "✅ Last Accessed timestamp included"
else
    echo "❌ Last Accessed missing"
fi

echo
echo "====================================="
echo "Full output saved to: info_test_output.txt"
echo "====================================="
