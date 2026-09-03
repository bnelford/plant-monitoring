import SwiftUI

struct MoistureBarView: View {
    let moisture: Double?
    let threshold: Double?
    let greenLo: Double?
    let greenHi: Double?

    private let barHeight: CGFloat = 10
    private let caretSize: CGFloat = 7

    /// Visible range of the bar (0..100), padded so the caret never clips.
    private var range: ClosedRange<Double> {
        let lo = min(threshold ?? 20, greenLo ?? 30, moisture ?? 50)
        let hi = max(greenHi ?? 60, moisture ?? 50)
        let pad = max((hi - lo) * 0.1, 5)
        return (lo - pad)...(hi + pad)
    }

    private func norm(_ v: Double) -> CGFloat {
        CGFloat((v - range.lowerBound) / (range.upperBound - range.lowerBound))
    }

    private func clampedNorm(_ v: Double?) -> CGFloat {
        guard let v else { return 0.5 }
        return min(max(norm(v), 0), 1)
    }

    private func loNorm() -> CGFloat { clampedNorm(greenLo) }
    private func hiNorm() -> CGFloat { clampedNorm(greenHi) }

    var body: some View {
        VStack(alignment: .leading, spacing: 3) {
            ZStack(alignment: .topLeading) {
                // Bar background — three color bands
                GeometryReader { geo in
                    let w = geo.size.width
                    let xLo = loNorm() * w
                    let xHi = hiNorm() * w

                    HStack(spacing: 0) {
                        Color.red
                            .frame(width: xLo)
                        Color.green
                            .frame(width: xHi - xLo)
                        Color.yellow
                            .frame(width: xHi)
                        Color.red
                    }
                    .frame(height: barHeight)
                    .clipShape(RoundedRectangle(cornerRadius: 4))
                }
                .frame(height: barHeight)

                // Caret — inverted triangle
                if let moisture {
                    GeometryReader { geo in
                        let x = clampedNorm(moisture) * geo.size.width
                        Path { p in
                            p.move(to: CGPoint(x: x, y: 0))
                            p.addLine(to: CGPoint(x: x - caretSize, y: -caretSize))
                            p.addLine(to: CGPoint(x: x + caretSize, y: -caretSize))
                            p.closeSubpath()
                        }
                        .fill(Color.white)
                        .shadow(color: .black.opacity(0.3), radius: 1)
                    }
                    .frame(height: 0)
                }
            }

            // Labels
            if let threshold, let greenLo, let greenHi {
                HStack {
                    Text("\(Int(threshold))%")
                        .foregroundStyle(.secondary)
                    Spacer()
                    Text("\(Int(greenLo))%")
                        .foregroundStyle(.secondary)
                    Spacer()
                    Text("\(Int(greenHi))%")
                        .foregroundStyle(.secondary)
                }
                .font(.caption2)
            }
        }
    }
}
