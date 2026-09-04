import SwiftUI

struct MoistureBarView: View {
    let moisture: Double?
    let threshold: Double?
    let greenLo: Double?
    let greenHi: Double?
    let targetTolerance: Double?
    let ledBandWidth: Double?

    private let barHeight: CGFloat = 10
    private let caretSize: CGFloat = 5
    private let labelHeight: CGFloat = 12

    private var tol: Double { targetTolerance ?? 10 }
    private var bw: Double { ledBandWidth ?? 20 }
    private var th: Double { threshold ?? 40 }
    private var gl: Double { greenLo ?? (th + tol) }
    private var gh: Double { greenHi ?? (th + bw + tol) }
    private var oh: Double { (greenHi ?? (th + bw + tol)) + tol }

    private var barMax: Double { max(100, oh + 10) }

    private func pct(_ v: Double) -> CGFloat {
        CGFloat(max(0, min(100, v / barMax * 100)))
    }

    var body: some View {
        GeometryReader { geo in
            let w = geo.size.width
            let topY: CGFloat = 0

            // Caret — inverted triangle above the bar
            if let m = moisture {
                let cx = w * pct(m) / 100
                Path { p in
                    p.move(to: CGPoint(x: cx - caretSize, y: topY))
                    p.addLine(to: CGPoint(x: cx, y: topY + caretSize * 1.2))
                    p.addLine(to: CGPoint(x: cx + caretSize, y: topY))
                    p.closeSubpath()
                }
                .fill(Color.white)
                .shadow(color: .black.opacity(0.5), radius: 1)
            }

            // Bar — 5 segments
            let barY = topY + caretSize + 2
            HStack(spacing: 0) {
                Color.red
                    .frame(width: w * pct(th) / 100)
                Color.yellow
                    .frame(width: w * (pct(gl) - pct(th)) / 100)
                Color.green
                    .frame(width: w * (pct(gh) - pct(gl)) / 100)
                Color.yellow
                    .frame(width: w * (pct(oh) - pct(gh)) / 100)
                Color.red
            }
            .frame(height: barHeight)
            .clipShape(RoundedRectangle(cornerRadius: 5))
            .position(x: w / 2, y: barY + barHeight / 2)

            // Labels — aligned to segment boundaries
            let labelY = barY + barHeight + 3
            Text("0%")
                .font(.system(size: 9))
                .foregroundStyle(.secondary)
                .position(x: 0, y: labelY)
            Text("\(Int(th))%")
                .font(.system(size: 9))
                .foregroundStyle(.secondary)
                .position(x: w * pct(th) / 100, y: labelY)
            Text("\(Int(gl))%")
                .font(.system(size: 9))
                .foregroundStyle(.secondary)
                .position(x: w * pct(gl) / 100, y: labelY)
            Text("\(Int(gh))%")
                .font(.system(size: 9))
                .foregroundStyle(.secondary)
                .position(x: w * pct(gh) / 100, y: labelY)
            Text("100%")
                .font(.system(size: 9))
                .foregroundStyle(.secondary)
                .position(x: w, y: labelY)
        }
        .frame(height: barHeight + caretSize + labelHeight + 8)
    }
}
