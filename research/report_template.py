"""Read the same adjacent C++ raw literals that form the offline replay."""
from pathlib import Path
import re


def race_template():
    source=(Path(__file__).resolve().parents[1]/"apps/race_report.hpp").read_text("utf8")
    # MSVC limits the length of one literal. C++ joins consecutive
    # literals without inserting whitespace between them.
    joined=re.sub(r'\)RHT"\s+u8R"RHT\(', "", source)
    begin,end=re.findall(r'u8R"RHT\((.*?)\)RHT"',joined,re.S)
    return begin,end
