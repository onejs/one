export const scrollDistanceWithRespectToSnapPoints = (
  defaultScrollValue: number,
  snapPoints?: readonly number[],
) => {
  'worklet'

  let snapPoint: number | undefined

  if (snapPoints) {
    snapPoint = snapPoints.find((offset) => offset >= defaultScrollValue)
  }

  return snapPoint ?? defaultScrollValue
}
