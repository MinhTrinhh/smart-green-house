# This report uses fontspec and system fonts, so it must use XeLaTeX.
# Keeping this choice local lets other projects use their own LaTeX engine.
$pdf_mode = 5;

# LaTeX Workshop's built-in latexmk recipe passes -pdf on the command line.
# That option selects latexmk's "pdflatex" rule, so make that rule invoke
# XeLaTeX for this project as well.
$pdflatex = 'xelatex %O %S';
