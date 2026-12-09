
ELF_PATH=$1

# get the directory of the script
DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
OPENOCD_DIR=$DIR/../openocd

# execute openocd
$OPENOCD_DIR/src/openocd -s $OPENOCD_DIR/tcl -f interface/picoprobe.cfg -f target/rp2040.cfg -c "program $ELF_PATH; reset; exit"
