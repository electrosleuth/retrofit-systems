#!/bin/bash

filename=$1
orig_str="Ref,Val,Package,PosX,PosY,Rot,Side"
replace_str="Designator,Val,Package,Mid X,Mid Y,Rotation,Layer"

sed -i -e "s/$orig_str/$replace_str/g" $filename