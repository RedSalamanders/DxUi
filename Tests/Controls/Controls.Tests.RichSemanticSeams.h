#pragma once
// Probes of the block-shared semantic storage (plan item W7.1): a second edit generator aimed at the values that depend on
// other blocks and at the seams between blocks, every sequence read in random order, the reuse fact the table carry
// rests on, held publications across long sessions, the index at the editor's cap and the windowed erase.
void TestSemanticSeamFuzzEqualsFreshBuild();
void TestSemanticSeamReplayFromFile();
void TestSemanticSeamEmptyTaskItemHoldingATable();
void TestSemanticSeamTableThenBlankLineEdit();
void TestSemanticSeamPublishedMapPassesPublicAdmission();
void TestSemanticSeamFuzzTiming(); // Controls.Tests.RichSemanticReadCost.cpp
void TestSemanticSeamBuilderAcrossParsers();
void TestSemanticSeamIndexAtTheCap();
void TestSemanticSeamWindowedEraseEqualsWholeText();
void TestSemanticSeamConcurrentReadsWhileEditing();
