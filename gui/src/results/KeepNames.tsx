import type { JSX } from 'react'
import { splitNames } from '../digestReport'

/// @p text with each protease name (Lys-C, Asp-N, ...) in one unbreakable
/// piece: a narrow column wraps before "Lys-C", never inside it. The text
/// itself is unchanged (an ordinary hyphen), so it copies and searches as
/// written.
export default function KeepNames({ text }: { text: string }): JSX.Element {
  const parts = splitNames(text)
  if (parts.length === 1) return <>{text}</>
  return (
    <>
      {parts.map((p, i) =>
        i % 2 === 1 ? (
          <span className="nobr" key={i}>
            {p}
          </span>
        ) : (
          p
        )
      )}
    </>
  )
}
