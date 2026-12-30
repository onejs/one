// Copyright 2019 Google LLC
#include "modules/skparagraph/src/ParagraphImpl.h"
#include "modules/skparagraph/src/TextWrapper.h"

#include <optional>
#include <string_view>

namespace skia {
namespace textlayout {

namespace {
struct LineBreakerWithLittleRounding {
    LineBreakerWithLittleRounding(SkScalar maxWidth, bool applyRoundingHack)
        : fLower(maxWidth - 0.25f)
        , fMaxWidth(maxWidth)
        , fUpper(maxWidth + 0.25f)
        , fApplyRoundingHack(applyRoundingHack) {}

    bool breakLine(SkScalar width) const {
        if (width < fLower) {
            return false;
        } else if (width > fUpper) {
            return true;
        }

        auto val = std::fabs(width);
        SkScalar roundedWidth;
        if (fApplyRoundingHack) {
            if (val < 10000) {
                roundedWidth = SkScalarRoundToScalar(width * 100) * (1.0f/100);
            } else if (val < 100000) {
                roundedWidth = SkScalarRoundToScalar(width *  10) * (1.0f/10);
            } else {
                roundedWidth = SkScalarFloorToScalar(width);
            }
        } else {
            if (val < 10000) {
                roundedWidth = SkScalarFloorToScalar(width * 100) * (1.0f/100);
            } else if (val < 100000) {
                roundedWidth = SkScalarFloorToScalar(width *  10) * (1.0f/10);
            } else {
                roundedWidth = SkScalarFloorToScalar(width);
            }
        }
        return roundedWidth > fMaxWidth;
    }

    SkScalar fLower, fMaxWidth, fUpper;
    bool fApplyRoundingHack;
};
// a placeholder that is a word of its own: an unglued one
bool separateWord(const Cluster* cluster) {
    return cluster->run().isPlaceholder() && !cluster->run().placeholderStyle()->fGlued;
}

}  // namespace

SkScalar TextWrapper::edgeLetterSpacing(const Cluster* first, const Cluster* end) const {
    if (end <= first) {
        return 0;
    }
    const auto clusters = fParagraph->clusters();
    return fParagraph->lineEdgeLetterSpacing(
        ClusterRange(first - clusters.data(), end - clusters.data()));
}

// Since we allow cluster clipping when they don't fit
// we have to work with stretches - parts of clusters
void TextWrapper::lookAhead(SkScalar& maxWidth, Cluster* endOfClusters, bool applyRoundingHack,
                            bool allowSoftHyphenBackoff) {

    reset();
    fEndLine.metrics().clean();
    fWords.startFrom(fEndLine.startCluster(), fEndLine.startPos());
    fClusters.startFrom(fEndLine.startCluster(), fEndLine.startPos());
    fClip.startFrom(fEndLine.startCluster(), fEndLine.startPos());

    LineBreakerWithLittleRounding breaker(maxWidth, applyRoundingHack);
    Cluster* nextNonBreakingSpace = nullptr;
    SkScalar trailingSpaces = 0;
    const auto paraText = fParagraph->text();
    const bool trackSoftHyphens = fTrackSoftHyphens && allowSoftHyphenBackoff;
    TextStretch lastFittingWords;
    lastFittingWords.startFrom(fEndLine.startCluster(), fEndLine.startPos());
    auto softHyphenAdvance = [&](const Cluster* c) -> SkScalar {
        if (!c || !c->isSoftHyphen() || c->textRange().end >= paraText.size()) {
            return 0;
        }
        return c->run().font().measureText("-", 1, SkTextEncoding::kUTF8);
    };
    auto recordFittingBreak = [&](TextStretch& stretch) {
        if (!trackSoftHyphens || stretch.empty()) return;
        const Cluster* last = stretch.endCluster();
        if (!last->isSoftHyphen()) {
            lastFittingWords = stretch;
            return;
        }
        const SkScalar widthWithHyphen =
                stretch.width() + softHyphenAdvance(last) -
                this->edgeLetterSpacing(fEndLine.startCluster(), last + 1);
        if (!breaker.breakLine(widthWithHyphen)) {
            lastFittingWords = stretch;
        }
    };
    bool brokeOnWidth = false;
    for (auto cluster = fEndLine.endCluster(); cluster < endOfClusters; ++cluster) {
        if (auto constraints = fParagraph->lineConstraints()) {
            maxWidth = constraints->advance(fEndLine.startCluster()->textRange().start,
                    cluster->textRange().start, fWords.width() + fClusters.width(), trailingSpaces);
            breaker = LineBreakerWithLittleRounding(maxWidth, applyRoundingHack);
        }
        trailingSpaces = cluster->isWhitespaceBreak() ? trailingSpaces + cluster->width() : 0;
        if (cluster->isHardBreak()) {
        } else if (
                // TODO: Trying to deal with flutter rounding problem. Must be removed...
                SkScalar width = fWords.width() + fClusters.width() + cluster->width();
                breaker.breakLine(width - this->edgeLetterSpacing(fEndLine.startCluster(), cluster + 1))) {
            if (cluster->isWhitespaceBreak() && cluster->isSoftBreak()) {
                // It's the end of the word
                fClusters.extend(cluster);
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, this->getClustersTrimmedWidth());
                fWords.extend(fClusters);
                recordFittingBreak(fWords);
                continue;
            } else if (separateWord(cluster)) {
                if (!fClusters.empty()) {
                    // Placeholder ends the previous word
                    fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, this->getClustersTrimmedWidth());
                    fWords.extend(fClusters);
                    recordFittingBreak(fWords);
                }

                if (cluster->width() - this->edgeLetterSpacing(cluster, cluster + 1) > maxWidth && fWords.empty()) {
                    if (fParagraph->paragraphStyle().keepOverlongWords()) {
                        fWords.extend(cluster);
                        recordFittingBreak(fWords);
                        continue;
                    }
                    // Placeholder is the only text and it's longer than the line;
                    // it does not count in fMinIntrinsicWidth
                    fClusters.extend(cluster);
                    fTooLongCluster = true;
                    fTooLongWord = true;
                } else {
                    // Placeholder does not fit the line; it will be considered again on the next line
                }
                brokeOnWidth = true;
                break;
            }

            const bool emergency = fParagraph->codeUnitHasProperty(
                cluster->textRange().start, SkUnicode::CodeUnitFlags::kCssEmergencyBreak);
            if (fParagraph->paragraphStyle().keepOverlongWords() && !emergency) {
                // the word moves to the next line, or overflows this one unbroken
                // with its trailing spaces when it is the line's first
                if (fWords.empty()) {
                    for (auto end = cluster; end < endOfClusters; ++end) {
                        if (end != cluster) {
                            if (auto constraints = fParagraph->lineConstraints()) {
                                maxWidth = constraints->advance(fEndLine.startCluster()->textRange().start,
                                        end->textRange().start, fWords.width() + fClusters.width(), trailingSpaces);
                                breaker = LineBreakerWithLittleRounding(maxWidth, applyRoundingHack);
                            }
                            trailingSpaces = end->isWhitespaceBreak() ? trailingSpaces + end->width() : 0;
                        }
                        fClusters.extend(end);
                        if (fClusters.endOfWord()) {
                            fHardLineBreak = end->isHardBreak();
                            cluster = end;
                            break;
                        }
                    }
                    fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, this->getClustersTrimmedWidth());
                    if (fClusters.endOfWord() && !fHardLineBreak) {
                        fWords.extend(fClusters);
                        recordFittingBreak(fWords);
                        continue;
                    }
                }
                brokeOnWidth = true;
                break;
            }

            // Walk further to see if there is a too long word, cluster or glyph
            SkScalar nextWordLength = fClusters.width();
            SkScalar nextShortWordLength = nextWordLength;
            // extending fWords clears fClusters, so the next word can start here.
            const auto wordStart = fClusters.empty() ? cluster : fClusters.startCluster();
            auto wordEnd = cluster;
            const bool overlongPrefix = fWords.empty() && !cluster->isIntraWordBreak() &&
                fClusters.width() + cluster->width() > maxWidth &&
                fClusters.width() + cluster->width() - this->edgeLetterSpacing(wordStart, cluster + 1) > maxWidth;
            if (overlongPrefix && fOverlongWordEnd != nullptr && cluster <= fOverlongWordEnd) {
                fTooLongWord = true;
                if (cluster->width() - this->edgeLetterSpacing(cluster, cluster + 1) > maxWidth) {
                    fClusters.extend(cluster);
                    fTooLongCluster = true;
                }
                brokeOnWidth = true;
                break;
            }
            bool nonNegative = true;
            for (auto further = cluster; further != endOfClusters; ++further) {
                if (further->isSoftBreak() || further->isHardBreak() || further->isWhitespaceBreak()) {
                    break;
                }
                if (separateWord(further)) {
                  // Placeholder ends the word
                  break;
                }

                if (nextWordLength > 0 && nextWordLength <= maxWidth && further->isIntraWordBreak()) {
                    // The cluster is spaces but not the end of the word in a normal sense
                    nextNonBreakingSpace = further;
                    nextShortWordLength = nextWordLength;
                }

                if (further->width() < 0) nonNegative = false;
                if (maxWidth == 0) {
                    // This is a tricky flutter case: layout(width:0) places 1 cluster on each line
                    nextWordLength = std::max(nextWordLength, further->width());
                } else {
                    nextWordLength += further->width();
                }
                wordEnd = further;
            }
            if (nextWordLength - this->edgeLetterSpacing(wordStart, wordEnd + 1) > maxWidth) {
                if (nextNonBreakingSpace != nullptr) {
                    // We only get here if the non-breaking space improves our situation
                    // (allows us to break the text to fit the word)
                    if (SkScalar shortLength = fWords.width() + nextShortWordLength;
                        !breaker.breakLine(shortLength - this->edgeLetterSpacing(
                            fEndLine.startCluster(), nextNonBreakingSpace + 1))) {
                        // We can add the short word to the existing line
                        fClusters = TextStretch(fClusters.startCluster(), nextNonBreakingSpace, fClusters.metrics().getForceStrut());
                        fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, nextShortWordLength -
                            this->edgeLetterSpacing(fClusters.startCluster(), nextNonBreakingSpace + 1));
                        fWords.extend(fClusters);
                        recordFittingBreak(fWords);
                    } else {
                        // We can place the short word on the next line
                        fClusters.clean();
                    }
                    // Either way we are not in "word is too long" situation anymore
                    brokeOnWidth = true;
                    break;
                }
                // If the word is too long we can break it right now and hope it's enough
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, nextWordLength -
                    this->edgeLetterSpacing(wordStart, wordEnd + 1));
                if (overlongPrefix && nonNegative) fOverlongWordEnd = wordEnd;
                if ((fClusters.endPos() - fClusters.startPos() > 1 &&
                     !fParagraph->paragraphStyle().deferOverlongWords()) ||
                    fWords.empty()) {
                    fTooLongWord = true;
                } else {
                    // Even if the word is too long there is a very little space on this line.
                    // let's deal with it on the next line.
                }
            }

            if (cluster->width() - this->edgeLetterSpacing(cluster, cluster + 1) > maxWidth) {
                fClusters.extend(cluster);
                fTooLongCluster = true;
                fTooLongWord = true;
            }
            brokeOnWidth = true;
            break;
        }

        if (separateWord(cluster)) {
            if (!fClusters.empty()) {
                // Placeholder ends the previous word (placeholders are ignored in trimming)
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, getClustersTrimmedWidth());
                fWords.extend(fClusters);
                recordFittingBreak(fWords);
            }

            // Placeholder is separate word and its width now is counted in minIntrinsicWidth
            fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, cluster->width() - this->edgeLetterSpacing(cluster, cluster + 1));
            fWords.extend(cluster);
            recordFittingBreak(fWords);
        } else {
            fClusters.extend(cluster);

            // Keep adding clusters/words
            if (fClusters.endOfWord() && !(cluster->run().isPlaceholder() && cluster->width() < 0)) {
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, getClustersTrimmedWidth());
                fWords.extend(fClusters);
                recordFittingBreak(fWords);
            }
        }

        if ((fHardLineBreak = cluster->isHardBreak())) {
            // Stop at the hard line break
            break;
        }
    }
    if (trackSoftHyphens && brokeOnWidth && !fHardLineBreak && !fWords.empty()) {
        const Cluster* last = fWords.endCluster();
        if (last->isSoftHyphen()) {
            const SkScalar widthWithHyphen =
                    fWords.width() + softHyphenAdvance(last) -
                    this->edgeLetterSpacing(fEndLine.startCluster(), last + 1);
            if (breaker.breakLine(widthWithHyphen) && !lastFittingWords.empty()) {
                fWords = lastFittingWords;
                fClusters.clean();
                fTooLongWord = false;
                fTooLongCluster = false;
            }
        }
    }
}

void TextWrapper::moveForward(bool hasEllipsis) {

    // We normally break lines by words.
    // The only way we may go to clusters is if the word is too long or
    // it's the first word and it has an ellipsis attached to it.
    // If nothing fits we show the clipping.
    if (!fWords.empty()) {
        fEndLine.extend(fWords);
#ifdef SK_IGNORE_SKPARAGRAPH_ELLIPSIS_FIX
        if (!fTooLongWord || hasEllipsis) { // Ellipsis added to a word
#else
        if (!fTooLongWord && !hasEllipsis) { // Ellipsis added to a grapheme
#endif
            return;
        }
    }
    if (!fClusters.empty()) {
        fEndLine.extend(fClusters);
        if (!fTooLongCluster) {
            return;
        }
    }

    if (!fClip.empty()) {
        // Flutter: forget the clipped cluster but keep the metrics
        fEndLine.metrics().add(fClip.metrics());
    }
}

// Special case for start/end cluster since they can be clipped
void TextWrapper::trimEndSpaces(TextAlign align) {
    // Remember the breaking position
    fEndLine.saveBreak();
    // Skip all space cluster at the end
    for (auto cluster = fEndLine.endCluster();
         cluster >= fEndLine.startCluster() && cluster->isWhitespaceBreak();
         --cluster) {
        fEndLine.trim(cluster);
    }
    fEndLine.trim();
}

SkScalar TextWrapper::getClustersTrimmedWidth() {
    // Move the end of the line to the left
    SkScalar width = 0;
    bool trailingSpaces = true;
    auto last = fClusters.endCluster();
    for (auto cluster = fClusters.endCluster(); cluster >= fClusters.startCluster(); --cluster) {
        if (separateWord(cluster)) {
            continue;
        }
        if (trailingSpaces) {
            if (!cluster->isWhitespaceBreak()) {
                width += cluster->trimmedWidth(cluster->endPos());
                trailingSpaces = false;
                last = cluster;
            }
            continue;
        }
        width += cluster->width();
    }
    return trailingSpaces ? width : width - this->edgeLetterSpacing(fClusters.startCluster(), last + 1);
}

// Trim the beginning spaces in case of soft line break
std::tuple<Cluster*, size_t, SkScalar> TextWrapper::trimStartSpaces(Cluster* endOfClusters) {

    if (fHardLineBreak) {
        // End of line is always end of cluster, but need to skip \n
        auto width = fEndLine.width();
        auto cluster = fEndLine.endCluster() + 1;
        while (cluster < fEndLine.breakCluster() && cluster->isWhitespaceBreak())  {
            width += cluster->width();
            ++cluster;
        }
        return std::make_tuple(fEndLine.breakCluster() + 1, 0, width);
    }

    // breakCluster points to the end of the line;
    // It's a soft line break so we need to move lineStart forward skipping all the spaces
    auto width = fEndLine.widthWithGhostSpaces();
    auto cluster = fEndLine.breakCluster() + 1;
    while (cluster < endOfClusters && cluster->isWhitespaceBreak()) {
        width += cluster->width();
        ++cluster;
    }

    if (fEndLine.breakCluster()->isWhitespaceBreak() && fEndLine.breakCluster() < endOfClusters) {
        // In case of a soft line break by the whitespace
        // fBreak should point to the beginning of the next line
        // (it only matters when there are trailing spaces)
        fEndLine.shiftBreak();
    }

    return std::make_tuple(cluster, 0, width);
}

// TODO: refactor the code for line ending (with/without ellipsis)
void TextWrapper::breakTextIntoLines(ParagraphImpl* parent,
                                     SkScalar maxWidth,
                                     const AddLineToParagraph& addLine) {
    fParagraph = parent;
    fOverlongWordEnd = nullptr;
    fHeight = 0;
    fMinIntrinsicWidth = std::numeric_limits<SkScalar>::min();
    fMaxIntrinsicWidth = std::numeric_limits<SkScalar>::min();

    auto span = parent->clusters();
    if (span.empty()) {
        return;
    }
    const auto paraText = parent->text();
    fTrackSoftHyphens =
            parent->paragraphStyle().getRenderSoftHyphens() &&
            std::string_view(paraText.data(), paraText.size()).find("\xC2\xAD") !=
                    std::string_view::npos;
    auto maxLines = parent->paragraphStyle().getMaxLines();
    auto align = parent->paragraphStyle().effective_align();
    auto unlimitedLines = maxLines == std::numeric_limits<size_t>::max();
    auto endlessLine = !SkIsFinite(maxWidth);
    auto hasEllipsis = parent->paragraphStyle().ellipsized();

    auto disableFirstAscent = parent->paragraphStyle().getTextHeightBehavior() & TextHeightBehavior::kDisableFirstAscent;
    auto disableLastDescent = parent->paragraphStyle().getTextHeightBehavior() & TextHeightBehavior::kDisableLastDescent;
    bool firstLine = true; // We only interested in fist line if we have to disable the first ascent

    SkScalar softLineMaxIntrinsicWidth = 0;
    fEndLine = TextStretch(span.data(), span.data(), parent->strutForceHeight());
    auto start = span.data();
    auto softLineStart = start;
    auto end = start + span.size() - 1;
    InternalLineMetrics maxRunMetrics;
    bool needEllipsis = false;
    // textkit gives every line of a hard paragraph the line height of that
    // paragraph's first character and draws its baseline the line's deepest
    // descent above the bottom; a paragraph without one takes the line's font
    // box, as usesFontLeading off does. react native raises every baseline by
    // one offset (RCTApplyBaselineOffset), which natural lines add below
    const auto& textKitLineHeights = parent->paragraphStyle().textKitLineHeights();
    const SkScalar textKitOffset = parent->paragraphStyle().textKitBaselineOffset();
    size_t textKitParagraph = 0;
    auto applyTextKitLineHeight = [&](Cluster* from, Cluster* to) {
        if (textKitLineHeights.empty()) {
            return;
        }
        SkScalar maxAscent = 0;
        SkScalar maxDescent = 0;
        Run* lastRun = nullptr;
        for (auto cluster = from; cluster <= to; ++cluster) {
            auto run = cluster->runOrNull();
            if (run == nullptr || run == lastRun || run->isPlaceholder()) {
                continue;
            }
            lastRun = run;
            maxAscent = std::max(maxAscent, -run->ascent());
            maxDescent = std::max(maxDescent, run->descent());
        }
        auto& metrics = fEndLine.metrics();
        auto lineHeight = textKitLineHeights[std::min(textKitParagraph, textKitLineHeights.size() - 1)];
        if (lineHeight > 0) {
            metrics.fAscent = maxDescent + textKitOffset - lineHeight;
            metrics.fDescent = maxDescent + textKitOffset;
        } else {
            metrics.fAscent = -maxAscent;
            metrics.fDescent = maxDescent + textKitOffset;
        }
        metrics.fLeading = 0;
    };
    const bool growForAttachments = parent->strutForceHeight() &&
                                    parent->paragraphStyle().attachmentsMayGrow();
    while (fEndLine.endCluster() != end) {

        LineConstraints* constraints = parent->lineConstraints();
        std::optional<TextWrapper> saved;
        if (constraints) saved = *this;
        const size_t lineStart = fEndLine.startCluster()->textRange().start;
        SkScalar lineWidth = constraints ? constraints->width(lineStart, lineStart, 0) : maxWidth;
        bool lastLine;
        for (;;) {
            lastLine = (hasEllipsis && unlimitedLines) || fLineNumber >= maxLines;
            needEllipsis = hasEllipsis && !endlessLine && lastLine;
            if (constraints) constraints->startLine(lineStart);
            this->lookAhead(lineWidth, end, parent->getApplyRoundingHack(), !needEllipsis);
            this->moveForward(needEllipsis);
            // a missing ligature can leave several glyph clusters in one grapheme.
            const auto continuesGrapheme = [&](Cluster* cluster) {
                return cluster < end && !fParagraph->codeUnitHasProperty(
                    cluster->textRange().start, SkUnicode::CodeUnitFlags::kGraphemeStart);
            };
            if (fTooLongWord && continuesGrapheme(fEndLine.endCluster() + 1) &&
                fParagraph->codeUnitHasProperty(fEndLine.endCluster()->textRange().start,
                                                SkUnicode::CodeUnitFlags::kCssEmergencyBreak)) {
                auto first = fEndLine.endCluster();
                while (first > fEndLine.startCluster() && continuesGrapheme(first)) --first;
                if (first == fEndLine.startCluster()) {
                    while (continuesGrapheme(fEndLine.endCluster() + 1)) {
                        fEndLine.extend(fEndLine.endCluster() + 1);
                    }
                } else {
                    while (fEndLine.endCluster() >= first) fEndLine.trim(fEndLine.endCluster());
                }
            }
            needEllipsis &= fEndLine.endCluster() < end - 1;
            this->trimEndSpaces(align);
            if (!constraints) break;
            const size_t lineEnd = fEndLine.endCluster()->textRange().end;
            const SkScalar next = constraints->width(lineStart, lineEnd, fEndLine.width());
            if (next == lineWidth && !constraints->needsRetry()) {
                constraints->commit(lineStart, lineEnd);
                break;
            }
            *this = *saved;
            lineWidth = next;
        }

        // For soft line breaks add to the line all the spaces next to it
        Cluster* startLine;
        size_t pos;
        SkScalar widthWithSpaces;
        std::tie(startLine, pos, widthWithSpaces) = this->trimStartSpaces(end);

        if (needEllipsis && !fHardLineBreak) {
            // This is what we need to do to preserve a space before the ellipsis
            fEndLine.restoreBreak();
            widthWithSpaces = fEndLine.widthWithGhostSpaces();
        }

        // If the line is empty with the hard line break, let's take the paragraph font (flutter???)
        if (fEndLine.metrics().isClean()) {
            fEndLine.setMetrics(parent->getEmptyMetrics());
        }

        SkScalar attachmentAscent = 0;
        SkScalar attachmentDescent = 0;
        // Deal with placeholder clusters == runs[@size==1]
        Run* lastRun = nullptr;
        for (auto cluster = fEndLine.startCluster(); cluster <= fEndLine.endCluster(); ++cluster) {
            auto r = cluster->runOrNull();
            if (r == lastRun) {
                continue;
            }
            lastRun = r;
            if (lastRun->placeholderStyle() != nullptr) {
                SkASSERT(lastRun->size() == 1);
                // Update the placeholder metrics so we can get the placeholder positions later
                // and the line metrics (to make sure the placeholder fits)
                lastRun->updateMetrics(&fEndLine.metrics());
                if (growForAttachments) {
                    attachmentAscent = std::min(attachmentAscent, lastRun->correctAscent());
                    attachmentDescent = std::max(attachmentDescent, lastRun->correctDescent());
                }
            }
        }

        // Before we update the line metrics with struts,
        // let's save it for GetRectsForRange(RectHeightStyle::kMax)
        maxRunMetrics = fEndLine.metrics();
        maxRunMetrics.fForceStrut = false;

        // TODO: keep start/end/break info for text and runs but in a better way that below
        TextRange textExcludingSpaces(fEndLine.startCluster()->textRange().start, fEndLine.endCluster()->textRange().end);
        TextRange text(fEndLine.startCluster()->textRange().start, fEndLine.breakCluster()->textRange().start);
        TextRange textIncludingNewlines(fEndLine.startCluster()->textRange().start, startLine->textRange().start);
        if (startLine == end) {
            textIncludingNewlines.end = parent->text().size();
            text.end = parent->text().size();
        }
        ClusterRange clusters(fEndLine.startCluster() - start, fEndLine.endCluster() - start + 1);
        ClusterRange clustersWithGhosts(fEndLine.startCluster() - start, startLine - start);

        if (disableFirstAscent && firstLine) {
            fEndLine.metrics().fAscent = fEndLine.metrics().fRawAscent;
        }
        if (disableLastDescent && (lastLine || (startLine == end && !fHardLineBreak ))) {
            fEndLine.metrics().fDescent = fEndLine.metrics().fRawDescent;
        }

        if (parent->strutEnabled()) {
            // Make sure font metrics are not less than the strut
            parent->strutMetrics().updateLineMetrics(fEndLine.metrics());
        }
        if (growForAttachments) {
            auto& metrics = fEndLine.metrics();
            metrics.fAscent = std::min(metrics.fAscent, attachmentAscent);
            metrics.fDescent = std::max(metrics.fDescent, attachmentDescent);
        }
        applyTextKitLineHeight(fEndLine.startCluster(), fEndLine.endCluster());

        SkScalar lineHeight = fEndLine.metrics().height(parent->paragraphStyle().hintingIsOn(), parent->paragraphStyle().advanceRoundingScale());
        firstLine = false;

        if (fEndLine.empty()) {
            // Correct text and clusters (make it empty for an empty line)
            textExcludingSpaces.end = textExcludingSpaces.start;
            clusters.end = clusters.start;
        }

        // In case of a force wrapping we don't have a break cluster and have to use the end cluster
        text.end = std::max(text.end, textExcludingSpaces.end);

        addLine(textExcludingSpaces,
                text,
                textIncludingNewlines, clusters, clustersWithGhosts, widthWithSpaces,
                fEndLine.startPos(),
                fEndLine.endPos(),
                SkVector::Make(0, fHeight),
                SkVector::Make(fEndLine.width(), lineHeight),
                fEndLine.metrics(),
                needEllipsis && !fHardLineBreak);

        softLineMaxIntrinsicWidth += widthWithSpaces;

        fMaxIntrinsicWidth = std::max(fMaxIntrinsicWidth, softLineMaxIntrinsicWidth -
            this->edgeLetterSpacing(softLineStart, startLine));
        if (fHardLineBreak) {
            softLineMaxIntrinsicWidth = 0;
            softLineStart = startLine;
            ++textKitParagraph;
        }
        // Start a new line
        fHeight += lineHeight;
        if (!fHardLineBreak || startLine != end) {
            fEndLine.clean();
        }
        fEndLine.startFrom(startLine, pos);
        parent->fMaxWidthWithTrailingSpaces = std::max(parent->fMaxWidthWithTrailingSpaces,
            widthWithSpaces - this->edgeLetterSpacing(start + clustersWithGhosts.start,
                                                     start + clustersWithGhosts.end));

        if (hasEllipsis && unlimitedLines) {
            // There is one case when we need an ellipsis on a separate line
            // after a line break when width is infinite
            if (!fHardLineBreak) {
                break;
            }
        } else if (lastLine) {
            // There is nothing more to draw
            fHardLineBreak = false;
            break;
        }

        const auto& gaps = parent->paragraphStyle().paragraphGaps();
        if (fHardLineBreak && textKitParagraph <= gaps.size()) {
            fHeight += gaps[textKitParagraph - 1];
        }
        ++fLineNumber;
    }

    // We finished formatting the text but we need to scan the rest for some numbers
    // TODO: make it a case of a normal flow
    if (fEndLine.endCluster() != nullptr) {
        auto lastWordLength = 0.0f;
        auto cluster = fEndLine.endCluster();
        auto wordStart = cluster;
        while (cluster != end || cluster->endPos() < end->endPos()) {
            fExceededMaxLines = true;
            if (cluster->isHardBreak()) {
                // Hard line break ends the word and the line
                fMaxIntrinsicWidth = std::max(fMaxIntrinsicWidth, softLineMaxIntrinsicWidth -
                    this->edgeLetterSpacing(softLineStart, cluster));
                softLineMaxIntrinsicWidth = 0;
                softLineStart = cluster + 1;
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, lastWordLength -
                    this->edgeLetterSpacing(wordStart, cluster));
                lastWordLength = 0;
                wordStart = cluster + 1;
            } else if (cluster->isWhitespaceBreak()) {
                // Whitespaces end the word
                softLineMaxIntrinsicWidth += cluster->width();
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, lastWordLength -
                    this->edgeLetterSpacing(wordStart, cluster));
                lastWordLength = 0;
                wordStart = cluster + 1;
            } else if (cluster->run().isPlaceholder()) {
                // Placeholder ends the previous word and creates a separate one
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, lastWordLength -
                    this->edgeLetterSpacing(wordStart, cluster));
                // Placeholder width now counts in fMinIntrinsicWidth
                softLineMaxIntrinsicWidth += cluster->width();
                fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, cluster->width() - this->edgeLetterSpacing(cluster, cluster + 1));
                lastWordLength = 0;
                wordStart = cluster + 1;
            } else {
                // Nothing out of ordinary - just add this cluster to the word and to the line
                softLineMaxIntrinsicWidth += cluster->width();
                lastWordLength += cluster->width();
            }
            ++cluster;
        }
        fMinIntrinsicWidth = std::max(fMinIntrinsicWidth, lastWordLength -
                    this->edgeLetterSpacing(wordStart, cluster));
        fMaxIntrinsicWidth = std::max(fMaxIntrinsicWidth, softLineMaxIntrinsicWidth -
            this->edgeLetterSpacing(softLineStart, cluster));

        if (parent->lines().empty()) {
            // In case we could not place even a single cluster on the line
            if (disableFirstAscent) {
                fEndLine.metrics().fAscent = fEndLine.metrics().fRawAscent;
            }
            if (disableLastDescent && !fHardLineBreak) {
                fEndLine.metrics().fDescent = fEndLine.metrics().fRawDescent;
            }
            fHeight = std::max(fHeight, fEndLine.metrics().height(parent->paragraphStyle().hintingIsOn(), parent->paragraphStyle().advanceRoundingScale()));
        }
    }

    if (fHardLineBreak) {
        if (disableLastDescent) {
            fEndLine.metrics().fDescent = fEndLine.metrics().fRawDescent;
        }

        // Last character is a line break
        if (parent->strutEnabled()) {
            // Make sure font metrics are not less than the strut
            parent->strutMetrics().updateLineMetrics(fEndLine.metrics());
        }
        applyTextKitLineHeight(fEndLine.breakCluster(), fEndLine.endCluster());

        ClusterRange clusters(fEndLine.breakCluster() - start, fEndLine.endCluster() - start);
        addLine(fEndLine.breakCluster()->textRange(),
                fEndLine.breakCluster()->textRange(),
                fEndLine.endCluster()->textRange(),
                clusters,
                clusters,
                0,
                0,
                0,
                SkVector::Make(0, fHeight),
                SkVector::Make(0, fEndLine.metrics().height(parent->paragraphStyle().hintingIsOn(), parent->paragraphStyle().advanceRoundingScale())),
                fEndLine.metrics(),
                needEllipsis);
        fHeight += fEndLine.metrics().height(parent->paragraphStyle().hintingIsOn(), parent->paragraphStyle().advanceRoundingScale());
        parent->lines().back().setMaxRunMetrics(maxRunMetrics);
    }

    if (parent->lines().empty()) {
        return;
    }
    // Correct line metric styles for the first and for the last lines if needed
    if (disableFirstAscent) {
        parent->lines().front().setAscentStyle(LineMetricStyle::Typographic);
    }
    if (disableLastDescent) {
        parent->lines().back().setDescentStyle(LineMetricStyle::Typographic);
    }
}

}  // namespace textlayout
}  // namespace skia
