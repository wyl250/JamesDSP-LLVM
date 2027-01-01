# Only transform a copy in the module staging area.
BEGIN {
    uuid = "f27317f4-c984-4de6-9a90-545759495bf2"
    type = "f98765f4-c321-5de6-9a45-123459495ab2"
    library = "<library name=\"jdsp\" path=\"libjamesdsp.so\"/>"
    effect = "<effect name=\"jamesdsp\" library=\"jdsp\" uuid=\"" uuid "\""
    if (backend == "aidl") effect = effect " type=\"" type "\""
    effect = effect "/>"
}
function xml(s,    tag) {
    # Copy comments and unrecognised tags verbatim, including multi-line comments.
    while (match(s, /<[^>]*>/)) {
        printf "%s", substr(s, 1, RSTART-1)
        tag = substr(s, RSTART, RLENGTH)
        if (substr(tag, 1, 4) == "<!--") {
            s = substr(s, RSTART+4)
            if (!match(s, /-->/)) exit 2
            printf "<!--%s", substr(s, 1, RSTART+2)
            s = substr(s, RSTART+3)
            continue
        }
        s = substr(s, RSTART+RLENGTH)
        if ((tag ~ /^<library[[:space:]]/ && tag ~ /name[[:space:]]*=[[:space:]]*["']jdsp["']/) ||
            (tag ~ /^<effect[[:space:]]/ && (index(tag, uuid) || tag ~ /name[[:space:]]*=[[:space:]]*["']jamesdsp["']/))) {
            if (tag !~ /\/>$/ && !sub(/^[[:space:]]*<\/(effect|library)>/, "", s)) exit 2
            continue
        }
        if (tag ~ /^<(libraries|effects)[[:space:]]*\/>$/) {
            if (tag ~ /^<libraries/) { print "<libraries>" library "</libraries>"; libs++ }
            else { print "<effects>" effect "</effects>"; fx++ }
            continue
        }
        printf "%s", tag
        if (tag ~ /^<libraries([[:space:]]|>)/ && !libs++) printf "\n        %s", library
        if (tag ~ /^<effects([[:space:]]|>)/ && !fx++) printf "\n        %s", effect
    }
    printf "%s", s
}
format == "xml" { text = text $0 "\n"; next }
{
    line = $0; sub(/#.*/, "", line)
    if (!skip && line ~ /^[[:space:]]*(jdsp|jamesdsp)[[:space:]]*[{]/) skip = 1
    if (skip) { if (line ~ /}/) skip = 0; next }
    print
    if (line ~ /^[[:space:]]*libraries[[:space:]]*[{]/ && !libs++)
        print "  jdsp {\n    path /vendor/lib64/soundfx/libjamesdsp.so\n  }"
    if (line ~ /^[[:space:]]*effects[[:space:]]*[{]/ && !fx++)
        print "  jamesdsp {\n    library jdsp\n    uuid " uuid "\n  }"
}
END {
    if (format == "xml") xml(text)
    if (!libs || !fx || skip) exit 2
}
