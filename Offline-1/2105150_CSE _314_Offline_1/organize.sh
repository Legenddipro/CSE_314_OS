#!/bin/bash
submission_dir="$1"
target_dir="$2"
test_dir="$3"
answer_dir="$4"
uzip="unzipped"
# Shift off those four so $@ now holds only the optional flags
shift 4
# -z tests if the following string has zero length.
if [ -z "$answer_dir" ]; then
    # Print an error to stderr and exit with failure
    echo "Usage: $0 <submissions> <target> <tests> <answers> -optional arguments " >&2
    exit 1
fi
verbose=false
noexecute=false
nolc=false
nocc=false
nofc=false
# Continues looping as long as there are more positional parameters
while [ $# -gt 0 ]; do
    case "$1" in
        -v) verbose=true; shift;;
        -noexecute) noexecute=true; shift;;
        -nolc) nolc=true; shift;;
        -nocc) nocc=true; shift;;
        -nofc) nofc=true; shift;;
        *)
            echo "Unknown option: $1" >&2
            exit1
            ;;
    esac
done
rm -rf "$target_dir"
rm -rf "$submission_dir"/"$uzip"
mkdir -p "$submission_dir"/"$uzip"
if [ -d "$target_dir" ]; then
    echo "Directory '$target_dir' already exists."
else
    mkdir -p "$target_dir"
    # echo "Created directory '$target_dir' ."
fi
sub_dirs=("C" "C++" "Java" "Python")
# Loop through and create each subdirectory
for lang in "${sub_dirs[@]}"; do
    mkdir -p "$target_dir/$lang"
done
# Enable nullglob so that the loop skips if no .zip files are found
shopt -s nullglob
# Collect all .zip files
zip_files=("$submission_dir"/*.zip)
# If no zip files, inform the user
if [ ${#zip_files[@]} -eq 0 ]; then
    echo "No zip files found in '$submission_dir'."
fi
# Loop over each .zip file and unzip it
for zip_file in "${zip_files[@]}"; do
    unzip -q -o "$zip_file" -d "$submission_dir"/"$uzip"
done
# Disable nullglob to restore default behavior
shopt -u nullglob
# Declare associative array mapping file extensions to language folder names
declare -A EXT_LANG=( [c]=C [cpp]=C++ [java]=Java [py]=Python )
# Declare associative array mapping file extensions to main file extensions
declare -A EXT_MAIN=( [c]=c [cpp]=cpp [java]=java [py]=py ) 

rm -rf "$target_dir/result.csv"
result_csv="$target_dir/result.csv"
header="student_id,student_name,language"
if ! $noexecute; then
    header+=",matched,not_matched"
fi
if ! $nolc; then
    header+=",line_count"
fi
if ! $nocc; then
    header+=",comment_count"
fi
if ! $nofc; then
    header+=",function_count"
fi
# Create columns here in result.csv
echo "$header" > "$result_csv" 
count_comments(){
    local file="$1"
    local ext="$2"
    local count
    # grep -c counts how many lines satisfy that pattern.
    if [[ "$ext" == "py" ]]; then
        count=$(grep -c '[[:space:]]*#' "$file" || true)
    else
        count=$(grep -c  '[[:space:]]*//' "$file" || true)
    fi
    echo "$count"
}
count_functions()
{
    local file="$1"
    local ext="$2"
    local count
    if [[ "$ext" == "py" ]]; then
        count=$(grep -c '^[[:space:]]*def ' "$file")
    else
    # “Find lines which, after any indentation, start with a non-space/non-slash character, have a name followed by a parenthesized argument list, optionally some spaces, then an opening brace {—while explicitly avoiding comment‐style lines that begin with /.”
        count=$(
            grep -E '^[[:space:]]*[^[:space:]/][^/]*\([^\)]*\)[[:space:]]*\{' "$file" \
            | grep -vE '^[[:space:]]*(if|for|while|switch)[[:space:]]*\(' \
            | wc -l
        )
    fi
    echo "$count"
}
execute_and_match() {
    local stu_dir="$1"
    local ext="$2"
    local matched=0
    local not_matched=0
    case "$ext" in 
    c)
        gcc "$stu_dir/main.$ext" -o "$stu_dir/main.out" >/dev/null 2>&1
        ;;
    java)
        javac -d "$stu_dir" "$stu_dir/Main.java"
    ;;
    
    cpp)
        g++ "$stu_dir/main.$ext" -o "$stu_dir/main.out" >/dev/null 2>&1
    ;;
    py)
    ;;
    esac
    for testfile in "$test_dir"/*; do
        num="${testfile##*test}";
        num="${num%.txt}"
        outfile="$stu_dir/out${num}.txt"
        if [[ "$ext" == "java" ]]; then
            java -cp "$stu_dir" Main < "$testfile" > "$outfile" 2>/dev/null
        elif [[ "$ext" == "py" ]]; then
            python3 "$stu_dir/main.$ext" < "$testfile" > "$outfile" 2>/dev/null
        else 
            ./"$stu_dir/main.out" < "$testfile" > "$outfile" 2>/dev/null
        fi

        if diff -q "$outfile" "$answer_dir"/ans"${num}".txt >/dev/null; then
            ((matched++))
        else
            ((not_matched++))
        fi
    done
    echo "$matched,$not_matched"
}

# Iterate over each entry in the source directory
for student_folder in "$submission_dir"/"$uzip"/*; do
    # Skip if not a directory
    # This is the logical OR operator in shell. If the command on the left fails, the command on the right is executed.
    [ -d "$student_folder" ] || continue
    # Get the base name of the student folder
    # basename is a Unix command that strips the directory path and returns just the folder or file name.
    folder_name=$(basename "$student_folder")
    ##*_ removes everything up to and including the last underscore.
    student_id="${folder_name##*_}"
    echo "Organizing files of "$student_id" "
    # % operator in ${var%pattern}
    # Removes the shortest match of pattern from the end of $var.
    # Here, pattern is _submission_*, which means “an underscore, the word submission, another underscore, then any characters.”
    base="${folder_name%_submission_*}"
    student_name="${base%_*}"
    # Start......................................................
    # Recursively find all code files with supported extensions and store them in an array
    # The find searches my current student folder ($student_folder) for regular files (-type f) whose names end in .c, .cpp, .java, or .py (case-insensitive via -iname). It prints one matching path per line.
    # The mapfile -t code_files reads each line of that “file” into the array code_files (the -t strips the trailing newline).
    mapfile -t code_files < <(
        find "$student_folder" -type f \( \
        -iname "*.c" -o -iname "*.cpp" -o -iname "*.java" -o -iname "*.py" \
        \)
    )

    # Use the single source file
    src_file="${code_files[0]}"
    #Extract file extension
    ext="${src_file##*.}"
    # Determine language and main extension based on file extension
    lang="${EXT_LANG[$ext]}"
    main_ext="${EXT_MAIN[$ext]}"   
    # Create a target directory for this student under the appropriate language folder
    dest_dir="$target_dir/$lang/$student_id"
    mkdir -p "$dest_dir"
    main=""
    if [[ "$main_ext" == "java" ]]; then
        # cp "$src_file" "$dest_dir/Main.$main_ext"
        main="Main"
    
    else
        main="main"
    # cp "$src_file" "$dest_dir/main.$main_ext"
    fi
    cp "$src_file" "$dest_dir/$main.$main_ext"
    row="$student_id,\"$student_name\",$lang"

    # ===[ 6. Analyze Metrics ]===
    if ! $noexecute; then
        echo "Executing files of "$student_id" "
         # Call the helper and split its two‐number output by comma          # EDITED
        IFS=',' read -r matched not_matched < <(execute_and_match "$dest_dir" "$main_ext")
        row+=",${matched},${not_matched}"
    fi
    # Count total lines in main.<ext>
    # wc is the “word count” command. With the -l flag, it counts lines instead of words.
    # The $( … ) syntax runs the command inside and captures its standard output. That output (a number like 42) becomes the value assigned to line_count.
    #  we feed the file’s contents into wc via the shell’s input‐redirection operator <. That makes wc output only the number of lines.
    if ! $nolc; then
        # line_count=$(wc -l < "$dest_dir/main.$main_ext")
        line_count=$(wc -l < "$dest_dir/$main.$main_ext")
        row+=",${line_count}";
    fi
    if ! $nocc; then
        # comment_count=$(count_comments "$dest_dir/main.$main_ext" "$ext")
        comment_count=$(count_comments "$dest_dir/$main.$main_ext" "$ext")
        row+=",${comment_count}";
    fi
    if ! $nofc; then
        # function_count=$(count_functions "$dest_dir/main.$main_ext" "$ext")
        function_count=$(count_functions "$dest_dir/$main.$main_ext" "$ext")
        row+=",${function_count}";
    fi
    
    
    echo "$row" >> "$result_csv"
done

echo "Done: results written to $result_csv"

