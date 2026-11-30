#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.RichMarkdown.h"
#include "Support.Tests.MarkdownBlockStorage.h"

// W7.1 commit 5: block-shared parser storage (its own translation unit: the Markdown tests' object reaches the section
// limit of an ASan build).
namespace
{
void TestMarkdownBlockStorageSharesUneditedBlocks()
{
    MarkdownBlockStorageTests::SharingAfterEdits(Require);
}
void TestMarkdownBlockStorageTextAcrossPieces()
{
    MarkdownBlockStorageTests::TextSequenceAcrossPieces(Require);
    MarkdownBlockStorageTests::SharedLinesAtTwoOffsets(Require);
    MarkdownBlockStorageTests::CrLfJoinsAcrossCuts(Require);
}
void TestMarkdownBlockStorageIndexShape()
{
#ifdef _DEBUG
    MarkdownBlockStorageTests::IndexShapeOverRandomSession(Require, 1500u);
#else
    MarkdownBlockStorageTests::IndexShapeOverRandomSession(Require, 6000u);
#endif
    MarkdownBlockStorageTests::RetentionBesideALargeBlock(Require);
}
void TestMarkdownCommandReadersAtPieceEdges()
{
    MarkdownBlockStorageTests::CommandReadersAtPieceEdges(Require);
}
} // namespace
__declspec(noinline) void RunMarkdownBlockStorageTests()
{
    DXUI_RUN_TEST(TestMarkdownBlockStorageSharesUneditedBlocks);
    DXUI_RUN_TEST(TestMarkdownBlockStorageTextAcrossPieces);
    DXUI_RUN_TEST(TestMarkdownBlockStorageIndexShape);
    DXUI_RUN_TEST(TestMarkdownCommandReadersAtPieceEdges);
}
